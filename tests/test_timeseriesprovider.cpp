// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Caleb Buahin
//
// Gates for TimeSeriesProviderComponent, driven through dlopen as a host
// drives it. Tables are written under tests/output, where they can be read
// after the run; the NetCDF files in tests/data come from
// tests/data/make_fixtures.py, which writes them with netCDF4-python.

#include "../src/text.h"

#include <gtest/gtest.h>

#include "hydrocouplesdk/componentabi.h"
#include "hydrocouplesdk/component/abstractmodelcomponent.h"
#include "hydrocouplesdk/data/idbasedexchangeitems.h"
#include "hydrocouplespatial.h"
#include "hydrocoupletemporal.h"

#include <nlohmann/json.hpp>

#include <dlfcn.h>

#include <filesystem>
#include <fstream>
#include <memory>

using namespace HydroCouple;
using namespace timeseriesprovider;
using Status = IModelComponent::ComponentStatus;
using StatusEvent = const std::shared_ptr<IComponentStatusChangeEventArgs> &;
using Json = nlohmann::json;

namespace {

//! Keeps the message of a component's last status change.
struct Told : public ISlot<StatusEvent>
{
    void operator()(const ISignal<StatusEvent> &, StatusEvent change) override
    {
        message = change->message();
    }
    std::string message;
};

//! A component with its arguments set and initialized, and what it said.
struct Provider
{
    std::shared_ptr<Told> slot = std::make_shared<Told>();
    std::unique_ptr<IModelComponent> component;
    HydroCouple::Temporal::ITimeModelComponent *timed = nullptr;

    IModelComponent *operator->() const { return component.get(); }
    //! What came with its last change of status.
    [[nodiscard]] const std::string &told() const { return slot->message; }

    //! The time it stands at.
    [[nodiscard]] std::string time() const
    {
        return dateTimeText(timed->currentDateTime()->julianDay());
    }
    [[nodiscard]] IOutput *output(const std::string &id) const
    {
        for (IOutput *output : component->outputs())
            if (output->id() == id)
                return output;
        ADD_FAILURE() << "no output \"" << id << "\"";
        return nullptr;
    }
    [[nodiscard]] std::vector<std::string> ids() const
    {
        std::vector<std::string> result;
        for (IOutput *output : component->outputs())
            result.push_back(output->id());
        return result;
    }
    [[nodiscard]] std::vector<std::string> names(const std::string &id) const
    {
        return dynamic_cast<IIdBasedComponentDataItem *>(output(id))
            ->identifiers();
    }
    [[nodiscard]] std::vector<double> values(const std::string &id) const
    {
        const IOutput *item = output(id);
        const int64_t length = item->shape().at(0), start = 0;
        EXPECT_EQ(item->shape().size(), 1u);
        EXPECT_EQ(item->dataKind(), DataKind::Float64);
        std::vector<double> result(static_cast<size_t>(length));
        BufferDescriptor destination;
        destination.data = result.data();
        destination.kind = DataKind::Float64;
        destination.rank = 1;
        destination.shape = &length;
        std::string message;
        EXPECT_TRUE(item->getValuesInto(
            destination, std::span<const int64_t>(&start, 1),
            std::span<const int64_t>(&length, 1), &message))
            << message;
        return result;
    }
    [[nodiscard]] const IUnit *unit(const std::string &id) const
    {
        return dynamic_cast<const IQuantity *>(output(id)->valueDefinition())
            ->unit();
    }
    //! The first value of \p id at every step to the end of the run.
    std::vector<double> run(const std::string &id)
    {
        std::vector<double> result;
        component->prepare();
        while (component->status() == Status::Updated)
        {
            result.push_back(values(id).front());
            component->update();
        }
        if (component->status() == Status::Done)
            result.push_back(values(id).front());
        return result;
    }
};

//! The plug-in, loaded once, and helpers that write files and set it up.
class TimeSeriesProviderTest : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_handle = dlopen(TIMESERIESPROVIDER_PLUGIN, RTLD_NOW | RTLD_LOCAL);
        ASSERT_NE(s_handle, nullptr) << dlerror();
        auto info = reinterpret_cast<HydroCoupleComponentInfoFn>(
            dlsym(s_handle, HYDROCOUPLE_COMPONENT_INFO_SYMBOL));
        ASSERT_NE(info, nullptr) << dlerror();
        s_info = dynamic_cast<IModelComponentInfo *>(info());
        ASSERT_NE(s_info, nullptr);
        std::filesystem::create_directories(TIMESERIESPROVIDER_OUTPUT_DIR);
    }
    static void TearDownTestSuite()
    {
        s_info = nullptr;
        if (s_handle)
            dlclose(s_handle);
        s_handle = nullptr;
    }

    //! Writes a file under tests/output and returns its path.
    static std::string write(const std::string &name, const std::string &text)
    {
        const std::filesystem::path path =
            std::filesystem::path(TIMESERIESPROVIDER_OUTPUT_DIR) / name;
        std::ofstream(path, std::ios::binary) << text;
        return path.string();
    }
    //! The path of a file of tests/data.
    static std::string data(const std::string &name)
    {
        return (std::filesystem::path(TIMESERIESPROVIDER_DATA_DIR) / name)
            .string();
    }

    //! An instance with \p settings, each one value or a list, initialized.
    static Provider make(const Json &settings)
    {
        Provider made;
        made.component = s_info->createComponentInstance();
        made.timed = dynamic_cast<HydroCouple::Temporal::ITimeModelComponent *>(
            made.component.get());
        made->initialize();
        EXPECT_EQ(made->status(), Status::Initialized);
        for (const auto &[id, value] : settings.items())
        {
            bool found = false;
            for (IArgument *argument : made->arguments())
                if (argument->id() == id)
                {
                    found = true;
                    std::string message;
                    const Json values =
                        value.is_array() ? value : Json::array({value});
                    EXPECT_TRUE(argument->initialize(
                        Json{{"values", values}}.dump(),
                        IArgument::ArgumentInputType::JSON, message))
                        << id << ": " << message;
                }
            EXPECT_TRUE(found) << "no argument " << id;
        }
        made->connect(made.slot);
        made->initialize();
        return made;
    }

    //! Initializes with \p settings, expects it to fail, returns the reason.
    static std::string refusal(const Json &settings)
    {
        const Provider made = make(settings);
        EXPECT_EQ(made->status(), Status::Failed) << settings;
        return made.told();
    }

    //! Two stations by the hour, 1 September 2001.
    static std::string hourly(const std::string &name = "hourly.csv")
    {
        return write(name, "Datetime,air,wind\n"
                           "2001-09-01 00:00,10,1\n"
                           "2001-09-01 01:00,20,3\n"
                           "2001-09-01 02:00,16,2\n");
    }

    static void *s_handle;
    static IModelComponentInfo *s_info;
};
void *TimeSeriesProviderTest::s_handle = nullptr;
IModelComponentInfo *TimeSeriesProviderTest::s_info = nullptr;

using Strings = std::vector<std::string>;
using Numbers = std::vector<double>;

//! Between two times of a file a value is good to the accuracy of a Julian
//! day, 0.04 ms.
void expectNear(const Numbers &values, const Numbers &expected)
{
    ASSERT_EQ(values.size(), expected.size());
    for (size_t i = 0; i < values.size(); ++i)
        EXPECT_NEAR(values[i], expected[i], 1e-6) << i;
}

#define EXPECT_HAS(text, part)                                                 \
    EXPECT_NE((text).find(part), std::string::npos) << (text)

} // namespace

// ── Text ──────────────────────────────────────────────────────────────────

TEST(Text, ReadsTimes)
{
    const std::vector<std::pair<std::string, std::string>> good = {
        {"2001-09-01", "2001-09-01 00:00:00"},
        {"2001-09-01 06:30", "2001-09-01 06:30:00"},
        {" 2001-09-01T06:30:15Z ", "2001-09-01 06:30:15"},
        {"2001/9/1 6:30", "2001-09-01 06:30:00"},
        {"09/01/2001 23:59:59", "2001-09-01 23:59:59"},
        {"12-31-2001 24:00", "2002-01-01 00:00:00"},
        {"2004-02-29", "2004-02-29 00:00:00"}};
    for (const auto &[text, expected] : good)
    {
        double julianDay = 0.0;
        EXPECT_TRUE(parseDateTime(text, julianDay)) << text;
        EXPECT_EQ(dateTimeText(julianDay), expected) << text;
    }
    double julianDay = 0.0;
    ASSERT_TRUE(parseDateTime("2000-01-01 12:00:00.5", julianDay));
    EXPECT_NEAR((julianDay - 2451545.0) * kDay, 0.5, 1e-4);

    for (const char *text :
         {"", "244.5", "09/01/01", "2001-02-29", "1900-02-29", "13/01/2001",
          "2001-09-01 1:00 PM", "2001-09-01 06:30:00-07:00",
          "2001-09-01 24:01", "2001-09-01 06:60", "2001-09-01 06:00:60",
          "2001-09/01", "2001-09-01 noon", "2001-09-0106:00"})
        EXPECT_FALSE(parseDateTime(text, julianDay)) << text;
}

TEST(Text, ReadsUnits)
{
    struct Case
    {
        const char *text;
        double factor, offset, mass, length, time, warmth, angle;
    };
    const double pi = 3.14159265358979323846;
    for (const Case &c : std::vector<Case>{
             {"", 1, 0, 0, 0, 0, 0, 0},
             {"1", 1, 0, 0, 0, 0, 0, 0},
             {"%", 0.01, 0, 0, 0, 0, 0, 0},
             {"W/m2", 1, 0, 1, 0, -3, 0, 0},
             {"W m-2", 1, 0, 1, 0, -3, 0, 0},
             {"W.m^-2", 1, 0, 1, 0, -3, 0, 0},
             {"MJ/m**2/day", 1e6 / 86400, 0, 1, 0, -3, 0, 0},
             {"mJ", 1e-3, 0, 1, 2, -2, 0, 0},
             {"ML/day", 1e3 / 86400, 0, 0, 3, -1, 0, 0},
             {"ml/day", 1e-6 / 86400, 0, 0, 3, -1, 0, 0},
             {"m3 s-1", 1, 0, 0, 3, -1, 0, 0},
             {"ft3/s", 0.3048 * 0.3048 * 0.3048, 0, 0, 3, -1, 0, 0},
             {"CFS", 0.3048 * 0.3048 * 0.3048, 0, 0, 3, -1, 0, 0},
             {"km h-1", 1 / 3.6, 0, 0, 1, -1, 0, 0},
             {"mg/L", 1e-3, 0, 1, -3, 0, 0, 0},
             {"hPa", 100, 0, 1, -1, -2, 0, 0},
             {"mm/hr", 1e-3 / 3600, 0, 0, 1, -1, 0, 0},
             {"0.01 m", 0.01, 0, 0, 1, 0, 0, 0},
             {"10^3 m", 1000, 0, 0, 1, 0, 0, 0},
             {"degC", 1, 273.15, 0, 0, 0, 1, 0},
             {"degree_Celsius", 1, 273.15, 0, 0, 0, 1, 0},
             {"degrees C", 1, 273.15, 0, 0, 0, 1, 0},
             {"K", 1, 0, 0, 0, 0, 1, 0},
             {"degF", 5.0 / 9, 273.15 - 32 * 5.0 / 9, 0, 0, 0, 1, 0},
             {"W m-2 degC-1", 1, 0, 1, 0, -3, -1, 0},
             {"degree", pi / 180, 0, 0, 0, 0, 0, 1}})
    {
        UnitMeaning unit;
        ASSERT_TRUE(parseUnit(c.text, unit)) << c.text;
        EXPECT_NEAR(unit.factor, c.factor, 1e-12 * c.factor) << c.text;
        EXPECT_NEAR(unit.offset, c.offset, 1e-9) << c.text;
        EXPECT_EQ(unit.powers[Axis::Mass], c.mass) << c.text;
        EXPECT_EQ(unit.powers[Axis::Length], c.length) << c.text;
        EXPECT_EQ(unit.powers[Axis::Time], c.time) << c.text;
        EXPECT_EQ(unit.powers[Axis::Temperature], c.warmth) << c.text;
        EXPECT_EQ(unit.powers[Axis::PlaneAngle], c.angle) << c.text;
    }
    UnitMeaning unit;
    for (const char *text : {"strong", "W/furlong", "W//m2", "W/", "m^", "-2"})
        EXPECT_FALSE(parseUnit(text, unit)) << text;
    // Nothing is left of a unit divided by itself.
    ASSERT_TRUE(parseUnit("kg kg-1", unit));
    EXPECT_TRUE(unit.powers.empty());
}

// ── The component and its clock ───────────────────────────────────────────

TEST_F(TimeSeriesProviderTest, StandsWithoutFilesAndSaysSo)
{
    Provider made = make(Json::object());
    EXPECT_EQ(made->status(), Status::Initialized);
    EXPECT_TRUE(made->outputs().empty());
    EXPECT_TRUE(made->inputs().empty());
    EXPECT_EQ(made->validate(), Strings{"No files: set the source argument"});
    EXPECT_EQ(made->status(), Status::Invalid);
    EXPECT_EQ(s_info->id(), "timeseriesprovider.component");
}

TEST_F(TimeSeriesProviderTest, GivesEachColumnAndStepsThroughTheFile)
{
    Provider made = make({{"source", hourly()}, {"time_step", 1800}});
    ASSERT_EQ(made->status(), Status::Initialized) << made.told();
    EXPECT_TRUE(made->validate().empty());
    EXPECT_EQ(made.ids(), (Strings{"air", "wind"}));
    EXPECT_EQ(made.names("air"), Strings{"air"});

    made->prepare();
    EXPECT_EQ(made->status(), Status::Updated);
    EXPECT_EQ(made.told(),
              "2 outputs, 2001-09-01 00:00:00 to 2001-09-01 02:00:00");
    EXPECT_EQ(made.time(), "2001-09-01 00:00:00");
    EXPECT_EQ(made.values("air"), Numbers{10});
    EXPECT_EQ(made.values("wind"), Numbers{1});
    EXPECT_EQ(dateTimeText(made.timed->nextDateTimeJulianDay()),
              "2001-09-01 00:30:00");
    const auto *period = made.timed->simulationPeriod();
    EXPECT_EQ(dateTimeText(period->julianDay()), "2001-09-01 00:00:00");
    EXPECT_EQ(dateTimeText(period->endJulianDay()), "2001-09-01 02:00:00");

    const std::vector<std::pair<double, double>> expected = {
        {15, 2}, {20, 3}, {18, 2.5}, {16, 2}};
    for (size_t i = 0; i < expected.size(); ++i)
    {
        EXPECT_EQ(made->status(), Status::Updated);
        made->update();
        EXPECT_NEAR(made.values("air").front(), expected[i].first, 1e-6) << i;
        EXPECT_NEAR(made.values("wind").front(), expected[i].second, 1e-6) << i;
    }
    EXPECT_EQ(made.time(), "2001-09-01 02:00:00");
    EXPECT_EQ(made->status(), Status::Done);
    EXPECT_EQ(dateTimeText(made.timed->nextDateTimeJulianDay()),
              "2001-09-01 02:00:00");
    made->finish();
    EXPECT_EQ(made->status(), Status::Finished);
}

TEST_F(TimeSeriesProviderTest, HoldsTheStartValuesBeforeItIsPrepared)
{
    // A host may prepare a component that reads them before this one.
    Provider made = make(
        {{"source", hourly()}, {"start_time", "2001-09-01 01:00"}});
    EXPECT_EQ(made->status(), Status::Initialized);
    EXPECT_EQ(made.values("air"), Numbers{20});
    // What cannot be had is no number, and prepare() says why.
    Provider early = make({{"source", hourly()},
                           {"start_time", "2001-08-01 01:00"}});
    EXPECT_EQ(early->status(), Status::Initialized);
    EXPECT_TRUE(std::isnan(early.values("air").front()));
    early->prepare();
    EXPECT_EQ(early->status(), Status::Failed);
}

TEST_F(TimeSeriesProviderTest, GivesColumnsAsElementsInTheirOrder)
{
    const std::string path = write(
        "shade.csv", "# from a test\nDatetime,L_2,L_1,\"Reach 3, lower\"\n"
                     "09/01/2001 00:00:00,1,2,3\n"
                     "09/01/2001 00:15:00,5,2,0\n");
    Provider made = make({{"source", path}, {"columns", "elements"}});
    ASSERT_EQ(made->status(), Status::Initialized) << made.told();
    EXPECT_EQ(made.ids(), Strings{"shade"});
    EXPECT_EQ(made.names("shade"),
              (Strings{"L_2", "L_1", "Reach 3, lower"}));
    made->prepare();
    EXPECT_EQ(made.values("shade"), (Numbers{1, 2, 3}));
    made->update(); // The file's own step: 15 minutes.
    EXPECT_EQ(made.time(), "2001-09-01 00:15:00");
    EXPECT_EQ(made.values("shade"), (Numbers{5, 2, 0}));
    EXPECT_EQ(made->status(), Status::Done);
}

TEST_F(TimeSeriesProviderTest, KeepsTheEarlierValueWhenAsked)
{
    Provider made = make({{"source", hourly()},
                          {"time_step", 1800},
                          {"interpolation", "previous"}});
    EXPECT_EQ(made.run("air"), (Numbers{10, 10, 20, 20, 16}));
}

TEST_F(TimeSeriesProviderTest, RunsWhereAllFilesHaveValues)
{
    const std::string other =
        write("other.csv", "time,rain\n2001-09-01 01:00,0.5\n"
                           "2001-09-01 02:00,1.5\n2001-09-01 03:00,2.5\n");
    Provider made = make({{"source", {hourly(), other}}});
    EXPECT_EQ(made.ids(), (Strings{"air", "wind", "rain"}));
    EXPECT_EQ(made.run("rain"), (Numbers{0.5, 1.5}));
    EXPECT_EQ(made.time(), "2001-09-01 02:00:00");

    // A start and an end of the user's own; the last step stays within.
    Provider own = make({{"source", hourly()},
                         {"start_time", "09/01/2001 00:30"},
                         {"end_time", "2001-09-01 01:50"},
                         {"time_step", 1800}});
    expectNear(own.run("air"), {15, 20, 18});
    EXPECT_EQ(own.time(), "2001-09-01 01:30:00");
    EXPECT_EQ(dateTimeText(own.timed->simulationPeriod()->endJulianDay()),
              "2001-09-01 01:30:00");
}

TEST_F(TimeSeriesProviderTest, KeepsExactTimesOverALongRun)
{
    // Twenty minutes is no whole part of a day in binary numbers.
    std::string text = "time,number\n";
    for (int i = 0; i <= 72 * 30; ++i)
        text += dateTimeText(2452153.5 + i / 72.0) + "," +
                std::to_string(i * i % 97) + "\n";
    Provider made = make({{"source", write("long.csv", text)}});
    const Numbers all = made.run("number");
    ASSERT_EQ(all.size(), 72u * 30u + 1u) << made.told();
    for (size_t i = 0; i < all.size(); ++i)
        ASSERT_EQ(all[i], static_cast<double>(i * i % 97)) << i;
}

TEST_F(TimeSeriesProviderTest, TakesAFileThatAHostChose)
{
    for (const auto &[text, type] :
         {std::pair{hourly(), IArgument::ArgumentInputType::File},
          std::pair{Json{{"@uri", hourly()}}.dump(),
                    IArgument::ArgumentInputType::JSON}})
    {
        Provider made = make(Json::object());
        std::string message;
        for (IArgument *argument : made->arguments())
            if (argument->id() == "source")
                EXPECT_TRUE(argument->initialize(text, type, message))
                    << message;
        made->initialize();
        EXPECT_EQ(made.ids(), (Strings{"air", "wind"}));
    }
}

TEST_F(TimeSeriesProviderTest, FindsRelativeNamesFromTheReferenceDirectory)
{
    hourly();
    const std::string folder = std::filesystem::path(data("")).string();
    Provider made = make({{"source", {"../output/hourly.csv", hourly()}},
                          {"fields", {{"a", "air", ""}}}});
    EXPECT_EQ(made->status(), Status::Failed); // No such folder from here.
    made->setReferenceDirectory(folder);
    made->initialize();
    EXPECT_HAS(made.told(), "\"air\" is in hourly.csv and in hourly.csv");
}

TEST_F(TimeSeriesProviderTest, MovesTheFilesTimes)
{
    Provider made = make({{"source", hourly()}, {"time_shift", -1800}});
    made->prepare();
    EXPECT_EQ(made.time(), "2001-08-31 23:30:00");
    EXPECT_EQ(made.values("air"), Numbers{10});
}

// ── What is missing ───────────────────────────────────────────────────────

TEST_F(TimeSeriesProviderTest, RefusesTimesOutsideTheFileUnlessHeld)
{
    Json settings = {{"source", hourly()},
                     {"start_time", "2001-08-31 23:00"},
                     {"end_time", "2001-09-01 03:00"}};
    Provider made = make(settings);
    made->prepare();
    EXPECT_EQ(made->status(), Status::Failed);
    EXPECT_EQ(made.told(),
              "hourly.csv: air has no values at 2001-08-31 23:00:00");

    settings["start_time"] = "2001-09-01 02:00";
    Provider late = make(settings);
    late->prepare();
    EXPECT_EQ(late->status(), Status::Updated);
    late->update();
    EXPECT_EQ(late->status(), Status::Failed);
    EXPECT_EQ(late.told(),
              "hourly.csv: air has no values at 2001-09-01 03:00:00");

    settings["start_time"] = "2001-08-31 23:00";
    settings["ends"] = "hold";
    EXPECT_EQ(make(settings).run("air"), (Numbers{10, 10, 20, 16, 16}));
}

TEST_F(TimeSeriesProviderTest, TreatsMissingValuesAsAsked)
{
    const std::string path = write("gaps.csv",
                                   "time,a,b\n2001-09-01 00:00,0,1\n"
                                   "2001-09-01 01:00,,1\n"
                                   "2001-09-01 02:00,-9999,1\n"
                                   "2001-09-01 03:00,6,1\n"
                                   "2001-09-01 04:00,NaN,1\n"
                                   "2001-09-01 06:00,12,1\n");
    Json settings = {
        {"source", path}, {"time_step", 1800}, {"missing_value", -9999}};
    Provider made = make(settings);
    made->prepare();
    EXPECT_EQ(made->status(), Status::Updated);
    made->update(); // 00:30 needs the value of 01:00.
    EXPECT_EQ(made->status(), Status::Failed);
    EXPECT_EQ(made.told(),
              "gaps.csv: a has no value at 2001-09-01 00:30:00");

    // Passed on: there is a value at 00:00, 03:00 and 06:00 only.
    settings["missing"] = "pass";
    Numbers all = make(settings).run("a");
    ASSERT_EQ(all.size(), 13u);
    for (size_t i = 0; i < all.size(); ++i)
        EXPECT_EQ(std::isnan(all[i]), i % 6 != 0) << i;

    // Filled across three hours.
    settings["largest_gap"] = 3 * 3600;
    settings["missing"] = "refuse";
    Provider filled = make(settings);
    expectNear(filled.run("a"), {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12});
    // A gap of three hours is longer than two.
    settings["largest_gap"] = 2 * 3600;
    Provider shorter = make(settings);
    EXPECT_EQ(shorter.run("a"), Numbers{0});
    EXPECT_EQ(shorter->status(), Status::Failed);

    // The earlier value holds for as long as the gap allows.
    settings["interpolation"] = "previous";
    settings["missing"] = "pass";
    all = make(settings).run("a");
    ASSERT_EQ(all.size(), 13u);
    for (const auto &[i, value] : std::map<size_t, double>{
             {0, 0}, {3, 0}, {4, 0}, {6, 6}, {10, 6}, {12, 12}})
        EXPECT_EQ(all[i], value) << i;
    EXPECT_TRUE(std::isnan(all[5]));
    EXPECT_TRUE(std::isnan(all[11]));
}

TEST_F(TimeSeriesProviderTest, CountsLinesTooFarApartAsAGap)
{
    const std::string path =
        write("holes.csv", "time,a\n2001-09-01 00:00,0\n2001-09-01 01:00,1\n"
                           "2001-09-01 05:00,5\n");
    Json settings = {{"source", path}, {"time_step", 3600}};
    expectNear(make(settings).run("a"), {0, 1, 2, 3, 4, 5});
    settings["largest_gap"] = 3600;
    Provider made = make(settings);
    EXPECT_EQ(made.run("a"), (Numbers{0, 1}));
    EXPECT_EQ(made.told(),
              "holes.csv: a has no value at 2001-09-01 02:00:00");
    // The earlier value holds for the hour, and no longer.
    settings["interpolation"] = "previous";
    Provider held = make(settings);
    EXPECT_EQ(held.run("a"), (Numbers{0, 1, 1}));
    EXPECT_EQ(held.told(),
              "holes.csv: a has no value at 2001-09-01 03:00:00");
}

TEST_F(TimeSeriesProviderTest, NamesTheElementThatIsMissing)
{
    const std::string path =
        write("one_missing.csv", "time,A,B\n2001-09-01,1,\n2001-09-02,1,2\n");
    Provider made = make({{"source", path}, {"columns", "elements"}});
    made->prepare();
    EXPECT_EQ(made.told(), "one_missing.csv: one_missing of \"B\" has "
                                 "no value at 2001-09-01 00:00:00");
}

// ── What to hand out ──────────────────────────────────────────────────────

TEST_F(TimeSeriesProviderTest, HandsOutWhatFieldsLists)
{
    Provider made =
        make({{"source", {hourly("page.csv"), hourly("lees.csv")}},
              {"fields",
               {{"page_air", "page:air", "degC", "", ""},
                {"", "lees:wind", "m/s", "0.5", "1"},
                {"", "", "", "", ""}}}});
    ASSERT_EQ(made->status(), Status::Initialized) << made.told();
    EXPECT_EQ(made.ids(), (Strings{"page_air", "lees:wind"}));
    EXPECT_EQ(made.run("lees:wind"), (Numbers{1.5, 2.5, 2}));
    EXPECT_EQ(made.values("page_air"), Numbers{16});

    const IUnit *unit = made.unit("page_air");
    EXPECT_EQ(unit->caption(), "degC");
    EXPECT_EQ(unit->conversionFactorToSI(), 1.0);
    EXPECT_EQ(unit->offsetToSI(), 273.15);
    EXPECT_EQ(unit->dimensions()->power(Axis::Temperature), 1.0);
    unit = made.unit("lees:wind");
    EXPECT_EQ(unit->dimensions()->power(Axis::Length), 1.0);
    EXPECT_EQ(unit->dimensions()->power(Axis::Time), -1.0);
}

TEST_F(TimeSeriesProviderTest, RefusesFieldsThatDoNotFit)
{
    const Json two = {hourly("page.csv"), hourly("lees.csv")};
    EXPECT_HAS(refusal({{"source", two}}),
               "Two outputs are called \"air\"");
    EXPECT_HAS(refusal({{"source", two}, {"fields", {{"air", "", ""}}}}),
               "\"air\" is in page.csv and in lees.csv; write it as "
               "file:name");
    EXPECT_HAS(
        refusal({{"source", two}, {"fields", {{"x", "page:rain", ""}}}}),
        "No file holds \"page:rain\"");
    EXPECT_HAS(refusal({{"source", two},
                        {"fields", {{"x", "page:air", "strong"}}}}),
               "x: the unit \"strong\" is not known");
    EXPECT_HAS(refusal({{"source", two},
                        {"fields", {{"x", "page:air", "", "half", ""}}}}),
               "x: \"half\" and \"\" must be numbers");
    EXPECT_HAS(refusal({{"source", two},
                        {"fields", {{"x", "page:air", "", "1", "0", "?"}}}}),
               "fields has more than 5 columns");
    EXPECT_HAS(refusal({{"source", data("gauges.nc")},
                        {"fields", {{"x", "profile", ""}}}}),
               "\"profile\" cannot be used: it has more than one dimension");
    EXPECT_HAS(refusal({{"source", data("gauges.nc")},
                        {"fields", {{"x", "stage", "degC"}}}}),
               "x: \"cm\" cannot be turned into \"degC\"");
}

TEST_F(TimeSeriesProviderTest, RefusesSettingsItCannotUse)
{
    const std::string path = hourly();
    for (const auto &[more, reason] :
         std::vector<std::pair<Json, std::string>>{
             {{{"source_format", "excel"}}, "source_format: \"excel\" is not "
                                            "one of: auto, csv, w2, swmm, "
                                            "netcdf"},
             {{{"interpolation", "spline"}}, "interpolation: \"spline\""},
             {{{"ends", "x"}}, "ends: \"x\""},
             {{{"missing", "x"}}, "missing: \"x\""},
             {{{"columns", "x"}}, "columns: \"x\""},
             {{{"largest_gap", 0}}, "largest_gap must be above 0"},
             {{{"time_step", 0}}, "time_step must be above 0"},
             {{{"day_one", "soon"}}, "day_one: \"soon\" is not a date"},
             {{{"start_time", "soon"}}, "start_time: \"soon\" does not read"},
             {{{"end_time", "soon"}}, "end_time: \"soon\" does not read"},
             {{{"end_time", "2001-08-01"}}, "before it starts"}})
    {
        Json settings = more;
        settings["source"] = path;
        EXPECT_HAS(refusal(settings), reason);
    }
    EXPECT_HAS(refusal({{"source", write("table.xyz", "")}}),
               "its ending does not tell its format; set source_format");
    EXPECT_HAS(
        refusal({{"source",
                  write("uneven.csv", "time,a\n2001-09-01,1\n2001-09-02,1\n"
                                      "2001-09-04,1\n")}}),
        "time_step must be given");
}

// ── Tables ────────────────────────────────────────────────────────────────

TEST_F(TimeSeriesProviderTest, ReadsTablesWithoutNamesAndWithTabs)
{
    Provider made = make({{"source", {write("bare.csv", "2001-09-01,1,2\n"
                                                        "2001-09-02,3,4\n"),
                                      write("tabs.txt",
                                            "time\tdepth\n2001-09-01\t7\n"
                                            "2001-09-02\t8\n")}}});
    EXPECT_EQ(made.ids(), (Strings{"bare_1", "bare_2", "depth"}));
    made->prepare();
    EXPECT_EQ(made.values("bare_2"), Numbers{2});
    EXPECT_EQ(made.values("depth"), Numbers{7});
}

TEST_F(TimeSeriesProviderTest, DropsAnEmptyLastColumn)
{
    // The shade tables of the older river model end every line this way.
    Provider made = make({{"source", write("ending.csv",
                                           "time,a,b,\n2001-09-01,1,2,\n"
                                           "2001-09-02,3,4,\n")},
                          {"columns", "elements"}});
    EXPECT_EQ(made.names("ending"), (Strings{"a", "b"}));
    made->prepare();
    made->update();
    EXPECT_EQ(made.values("ending"), (Numbers{3, 4}));
}

TEST_F(TimeSeriesProviderTest, ReadsW2FilesByTheirColumnsOfEight)
{
    // The values of the last line but one run into each other, as in the
    // constituent files of the Lake Powell model.
    const std::string path =
        write("Cin.npt", "Colorado River Inflow Constituents\r\nSep 2001\r\n"
                         "    JDAY     TDS   CBOD1   CBOD2\r\n"
                         "    244.    569.0.0864600.132289\r\n"
                         " 244.500 571.0000.0896390.129851\r\n"
                         "245.0000    573.  0.0800  0.1300\r\n\r\n");
    EXPECT_HAS(refusal({{"source", path}}),
               "Cin.npt, line 4: the time 244. is a day number; give day_one");
    Provider made = make({{"source", path}, {"day_one", "2001-01-01"}});
    ASSERT_EQ(made->status(), Status::Initialized) << made.told();
    EXPECT_EQ(made.ids(), (Strings{"TDS", "CBOD1", "CBOD2"}));
    made->prepare();
    EXPECT_EQ(made.time(), "2001-09-01 00:00:00");
    EXPECT_EQ(made.values("TDS"), Numbers{569});
    EXPECT_EQ(made.values("CBOD1"), Numbers{0.08646});
    EXPECT_EQ(made.values("CBOD2"), Numbers{0.132289});
    made->update();
    EXPECT_EQ(made.time(), "2001-09-01 12:00:00");
    EXPECT_EQ(made.values("CBOD1"), Numbers{0.089639});
}

TEST_F(TimeSeriesProviderTest, ReadsSwmmFiles)
{
    const std::string path =
        write("Rain.dat", ";rain gage\n09/01/2001 00:00 0.1\n"
                          "           01:00 0.2 ; the same day\n"
                          "09/01/2001 2.5 0.35\n\n9/2/2001 0:00:00 0\n");
    Provider made = make({{"source", path}, {"time_step", 1800}});
    EXPECT_EQ(made.ids(), Strings{"Rain"});
    const Numbers all = made.run("Rain");
    ASSERT_EQ(all.size(), 49u) << made.told();
    EXPECT_EQ(all[0], 0.1);
    EXPECT_EQ(all[2], 0.2);
    EXPECT_NEAR(all[3], 0.25, 1e-9);
    EXPECT_EQ(all[5], 0.35);
    EXPECT_EQ(all[48], 0.0);
}

TEST_F(TimeSeriesProviderTest, RefusesTablesWithTheLineAtFault)
{
    const std::string day = "time,a\n2001-09-01,1\n";
    for (const auto &[name, text, reason] :
         std::vector<std::tuple<std::string, std::string, std::string>>{
             {"word.csv", day + "2001-09-02,x\n",
              "word.csv, line 3: \"x\" is not a number"},
             {"noon.csv", day + "2001-09-02 1:00 PM,2\n",
              "line 3: \"2001-09-02 1:00 PM\" is not a time"},
             {"wide.csv", day + "2001-09-02,2,3\n",
              "line 3: it has 2 values where the first line has 1"},
             {"short.csv", "time,a,b\n2001-09-01,1\n",
              "line 2: it has 1 values under 2 names"},
             {"back.csv", day + "2001-08-02,2\n",
              "its times must rise, and number 2, 2001-08-02 00:00:00, does "
              "not"},
             {"twice.csv", day + "2001-09-01,2\n", "its times must rise"},
             {"unnamed.csv", "time,a,\n2001-09-01,1,2\n",
              "the column of values 2 has no name"},
             {"empty.csv", "time,a\n", "it holds no times"},
             {"days.csv", "time,a\n244,1\n", "give day_one"},
             {"alone.csv", "time\n2001-09-01\n", "line 1: \"time\""},
             {"pair.dat", "00:00 1\n",
              "line 1: it must hold a date, a time and a value"},
             {"when.dat", "13/01/2001 00:00 1\n",
              "\"13/01/2001 00:00\" is not a date and time"}})
        EXPECT_HAS(refusal({{"source", write(name, text)}}), reason);
    EXPECT_HAS(refusal({{"source", data("none.csv")}}), "none.csv");
    EXPECT_HAS(
        refusal({{"source", write("same.csv", "time,a,a\n2001-09-01,1,2\n")},
                 {"columns", "elements"}}),
        "same.csv: two elements of same are called \"a\"");
}

// ── NetCDF ────────────────────────────────────────────────────────────────

TEST_F(TimeSeriesProviderTest, ReadsGaugesFromNetcdf)
{
    Provider made = make({{"source", data("gauges.nc")},
                          {"end_time", "2001-09-01 01:00"}});
    ASSERT_EQ(made->status(), Status::Initialized) << made.told();
    EXPECT_EQ(made.ids(), (Strings{"water_temperature", "stage"}));
    EXPECT_EQ(made.names("stage"), (Strings{"LF", "RM 33"}));
    made->prepare();
    EXPECT_HAS(made.told(), "left out: profile (it has more than one "
                                  "dimension beside time), remark (it holds "
                                  "no numbers), odour (odour: the unit "
                                  "\"strong\" is not known)");
    EXPECT_EQ(made.time(), "2001-09-01 00:00:00");
    EXPECT_EQ(made.values("water_temperature"), (Numbers{280, 290}));
    EXPECT_EQ(made.values("stage"), (Numbers{100, 105}));
    made->update();
    EXPECT_EQ(made.values("water_temperature"), (Numbers{282, 292}));
    EXPECT_EQ(made.values("stage"), (Numbers{100.5, 105.5}));
    EXPECT_EQ(made.unit("stage")->conversionFactorToSI(), 0.01);
}

TEST_F(TimeSeriesProviderTest, TurnsTheFilesUnitAndFindsItsGaps)
{
    Json settings = {{"source", data("gauges.nc")},
                     {"fields",
                      {{"celsius", "water_temperature", "degC"},
                       {"meters", "stage", "m"}}}};
    Provider made = make(settings);
    made->prepare();
    EXPECT_NEAR(made.values("celsius").at(1), 290 - 273.15, 1e-12);
    EXPECT_NEAR(made.values("meters").at(1), 1.05, 1e-12);
    EXPECT_EQ(made.run("meters").size(), 2u);
    EXPECT_EQ(made.told(), "gauges.nc: stage of \"RM 33\" has no value "
                                 "at 2001-09-01 02:00:00");
    settings["largest_gap"] = 7200;
    Provider filled = make(settings);
    filled->prepare();
    filled->update();
    filled->update();
    EXPECT_NEAR(filled.values("meters").at(1), 1.06, 1e-6);
    EXPECT_NEAR(filled.values("meters").at(0), 1.01, 1e-12);
}

TEST_F(TimeSeriesProviderTest, ReadsOneCellOfAGridAndItsClock)
{
    Provider made = make({{"source", data("cell.nc")},
                          {"missing", "pass"},
                          {"fields", {{"wind", "", "m/s"}}}});
    ASSERT_EQ(made->status(), Status::Initialized) << made.told();
    made->prepare();
    // Midnight on a clock 7 hours behind universal time.
    EXPECT_EQ(made.time(), "2001-09-01 07:00:00");
    EXPECT_NEAR(made.values("wind").at(0), 10, 1e-12);
    made->update();
    EXPECT_EQ(made.time(), "2001-09-01 08:00:00");
    EXPECT_TRUE(std::isnan(made.values("wind").at(0)));
    made->update();
    EXPECT_NEAR(made.values("wind").at(0), 20, 1e-12);

    // The intervals of the clock are no series; a variable that was never
    // written holds the library's fill value.
    Provider all = make({{"source", data("cell.nc")}});
    EXPECT_EQ(all.ids(), (Strings{"wind", "never_written"}));
    all->prepare();
    EXPECT_HAS(all.told(), "never_written has no value");
}

TEST_F(TimeSeriesProviderTest, RefusesNetcdfItCannotRead)
{
    EXPECT_HAS(refusal({{"source", data("bad_calendar.nc")}}),
               "bad_calendar.nc, time: the calendar \"noleap\" cannot be used");
    EXPECT_HAS(refusal({{"source", data("bad_unit.nc")}}),
               "\"months since 2001-01-01\" cannot be read");
    EXPECT_HAS(refusal({{"source", data("bad_epoch.nc")}}),
               "begins before the calendar of today");
    EXPECT_HAS(refusal({{"source", data("bad_order.nc")}}),
               "its times must rise, and number 3");
    EXPECT_HAS(refusal({{"source", data("bad_mesh.nc")}}),
               "light has 3 values where the mesh \"line\" has 1 places");
    EXPECT_HAS(refusal({{"source", data("absent.nc")}}), "absent.nc: ");
    EXPECT_HAS(refusal({{"source", write("text.nc", "not NetCDF")}}),
               "text.nc: ");
}

// ── Meshes ────────────────────────────────────────────────────────────────

TEST_F(TimeSeriesProviderTest, PutsValuesOnAMeshOfFaces)
{
    namespace Spatial = HydroCouple::Spatial;
    Provider made = make({{"source", data("faces.nc")}});
    ASSERT_EQ(made->status(), Status::Initialized) << made.told();
    EXPECT_EQ(made.ids(), (Strings{"on_face", "on_edge", "on_node"}));
    made->prepare();
    EXPECT_EQ(made.time(), "2001-09-01 00:00:00");
    made->update();
    EXPECT_EQ(made.time(), "2001-09-01 12:00:00");
    EXPECT_EQ(made.values("on_face"), (Numbers{100, 101, 102}));
    EXPECT_EQ(made.names("on_face"), (Strings{"0", "1", "2"}));
    for (const auto &[id, location, count] :
         {std::tuple{"on_face", Spatial::MeshLocation::Face, 3},
          std::tuple{"on_edge", Spatial::MeshLocation::Edge, 9},
          std::tuple{"on_node", Spatial::MeshLocation::Node, 7}})
    {
        const auto *item =
            dynamic_cast<Spatial::IPolyhedralSurfaceComponentDataItem *>(
                made.output(id));
        ASSERT_NE(item, nullptr) << id;
        EXPECT_EQ(item->location(), location) << id;
        EXPECT_EQ(item->shape(), std::vector<int64_t>{count}) << id;
        ASSERT_NE(item->polyhedralSurface(), nullptr) << id;
        EXPECT_EQ(item->polyhedralSurface()->patchCount(), 3) << id;
        EXPECT_EQ(made.values(id).back(), 100 + count - 1) << id;
    }
}

TEST_F(TimeSeriesProviderTest, PutsValuesOnTheReachesOfARiver)
{
    namespace Spatial = HydroCouple::Spatial;
    Provider made = make({{"source", data("river.nc")}, {"time_step", 900}});
    ASSERT_EQ(made->status(), Status::Initialized) << made.told();
    made->prepare();
    made->update();
    EXPECT_EQ(made.time(), "2001-09-01 06:15:00");
    EXPECT_EQ(made.names("light"), (Strings{"L_-24", "L_-23"}));
    expectNear(made.values("light"), {20, 40});
    expectNear(made.values("level"), {3.5, 2.5, 1.5});

    const auto *light = dynamic_cast<Spatial::IGeometryComponentDataItem *>(
        made.output("light"));
    ASSERT_NE(light, nullptr);
    EXPECT_EQ(light->geometryType(),
              Spatial::IGeometry::GeometryType::LineString);
    ASSERT_EQ(light->geometryCount(), 2);
    const auto *bend =
        dynamic_cast<Spatial::ILineString *>(light->geometry(1));
    ASSERT_NE(bend, nullptr);
    ASSERT_EQ(bend->pointCount(), 3);
    EXPECT_EQ(bend->point(1)->x(), 15);
    EXPECT_EQ(bend->point(1)->y(), 7);
    EXPECT_EQ(light->envelope()->maxY(), 7);

    const auto *level = dynamic_cast<Spatial::IGeometryComponentDataItem *>(
        made.output("level"));
    ASSERT_NE(level, nullptr);
    EXPECT_EQ(level->geometryType(), Spatial::IGeometry::GeometryType::Point);
    ASSERT_EQ(level->geometryCount(), 3);
    EXPECT_EQ(dynamic_cast<Spatial::IPoint *>(level->geometry(2))->x(), 20);
}
