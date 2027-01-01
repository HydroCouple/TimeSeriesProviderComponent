// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Caleb Buahin

/*!
 * \file   timeseriesprovidercomponent.cpp
 * \brief  TimeSeriesProviderComponent: time series from files, handed to
 *         other components on a clock.
 *
 * A model that takes the weather, the light or the inflow of a place needs
 * one value for each of its elements at the time it stands at. Files hold
 * such values in many ways: a table with a column for every quantity, a
 * table with a column for every river reach, a NetCDF file with a value for
 * every cell of a mesh. This component reads them, keeps a clock that moves
 * a step at a time beside the models' own, and holds the values of its
 * current time in its outputs. It knows no model.
 */

#include "netcdffile.h"
#include "source.h"
#include "text.h"

#include "hydrocouplesdk/componentabi.h"

#include "hydrocouplesdk/component/abstractmodelcomponent.h"
#include "hydrocouplesdk/component/abstractmodelcomponentinfo.h"
#include "hydrocouplesdk/core/dimension.h"
#include "hydrocouplesdk/core/unit.h"
#include "hydrocouplesdk/core/valuedefinition.h"
#include "hydrocouplesdk/data/argument1d.h"
#include "hydrocouplesdk/data/argument2d.h"
#include "hydrocouplesdk/data/idbasedexchangeitems.h"
#include "hydrocouplesdk/io/ugridreader.h"
#include "hydrocouplesdk/spatial/envelopeadapter.h"
#include "hydrocouplesdk/spatial/geometryadapters.h"
#include "hydrocouplesdk/spatial/meshadapters.h"
#include "hydrocouplesdk/temporal/timedata.h"
#include "hydrocouplesdk/version.h"

#include <string_view>

// The component and its host share the SDK's classes across the plug-in
// boundary, so both must be built with the release CMakeLists.txt names.
static_assert(std::string_view(HYDROCOUPLESDK_VERSION) == TIMESERIESPROVIDER_SDK_VERSION,
              "This is not the HydroCoupleSDK release named in CMakeLists.txt");

using namespace HydroCouple;
using namespace HydroCouple::SDK;
using namespace timeseriesprovider;

/*!
 * \brief The component and its parts. They are in an unnamed namespace because
 *        the library exports nothing but the entry points a host asks for.
 */
namespace {

using HydroCouple::Spatial::MeshLocation;

//! Two times nearer than this, in days, are the same: half a millisecond. A
//! Julian day in double precision is good to 0.04 ms.
constexpr double kSame = 0.0005 / kDay;

// ── Arguments and outputs of the component's own ──────────────────────────

/*!
 * \brief The `source` argument: one or more files.
 *
 * Takes them as a list of names, or one as a file or an address that a host
 * chose. The name itself is the value; the file is opened when the component
 * initializes.
 */
class FilesArgument : public Argument1DString
{
  public:
    /*!
     * \brief Creates the argument with one empty name.
     * \param[in] id         Its ID.
     * \param[in] dimension  Its one dimension; borrowed.
     * \param[in] definition What its text is; borrowed.
     * \param[in] component  The component it belongs to.
     */
    FilesArgument(std::string_view id, Dimension *dimension,
                  ValueDefinition *definition, IModelComponent *component)
      : Argument1DString(id, dimension, 1, definition, component)
    {
        addFileFilter("Time series (*.csv *.txt *.npt *.dat *.nc)");
    }

    using Argument1DString::initialize;

    //! Takes the name of a chosen file instead of reading it as a list.
    [[nodiscard]] bool initialize(const std::string &value,
                                  ArgumentInputType type,
                                  std::string &message) override
    {
        std::string name;
        if (type == ArgumentInputType::File || type == ArgumentInputType::URL)
            name = value;
        else if (!IO::jsonUriReference(value, name))
            return Argument1DString::initialize(value, type, message);
        return Argument1DString::initialize(
            nlohmann::json::array({name}).dump(), ArgumentInputType::JSON,
            message);
    }
};

/*!
 * \brief A mesh of a file, as the outputs on it show it to a host.
 */
struct Shape
{
    IO::MeshDefinition mesh; //!< As read.
    //! Its faces; made when a host first asks, null without faces.
    std::unique_ptr<SDK::Spatial::PolyhedralSurfaceAdapter> surface;
    //! Without faces: the courses of its edges.
    std::vector<std::unique_ptr<SDK::Spatial::GeometryAdapter>> edges;
    //! Without faces: its nodes.
    std::vector<std::unique_ptr<SDK::Spatial::GeometryAdapter>> nodes;
    SDK::Spatial::EnvelopeAdapter envelope; //!< Around `edges` and `nodes`.
};

/*!
 * \brief An output on the faces, edges or nodes of a mesh that has faces.
 */
class MeshOutput
    : public IdBasedOutputDouble,
      public virtual HydroCouple::Spatial::IPolyhedralSurfaceComponentDataItem
{
  public:
    /*!
     * \brief Creates the output with one value per element.
     * \param[in] id        Its ID.
     * \param[in] names     The elements' names.
     * \param[in] quantity  What the values are; borrowed.
     * \param[in] component The component it belongs to.
     * \param[in] shape     The mesh.
     * \param[in] location  What the elements are on it.
     */
    MeshOutput(std::string_view id, const std::vector<std::string> &names,
               Quantity *quantity, IModelComponent *component,
               std::shared_ptr<Shape> shape, MeshLocation location)
      : IdBasedOutputDouble(id, names, quantity, component),
        m_shape(std::move(shape)), m_location(location)
    {
    }

    //! \returns The mesh.
    [[nodiscard]] HydroCouple::Spatial::IPolyhedralSurface *
    polyhedralSurface() const override
    {
        if (!m_shape->surface)
            m_shape->surface =
                std::make_unique<SDK::Spatial::PolyhedralSurfaceAdapter>(
                    SDK::Spatial::polyhedralSurfaceFromMesh(m_shape->mesh),
                    m_shape->mesh);
        return m_shape->surface.get();
    }
    //! \returns What the elements are on the mesh.
    [[nodiscard]] MeshLocation location() const override { return m_location; }
    //! \returns Scalar.
    [[nodiscard]] HydroCouple::Spatial::SpatialDataType
    meshDataType() const override
    {
        return HydroCouple::Spatial::SpatialDataType::Scalar;
    }
    //! \returns Unknown: the values have no direction.
    [[nodiscard]] HydroCouple::Spatial::VectorBasis
    vectorBasis() const override
    {
        return HydroCouple::Spatial::VectorBasis::Unknown;
    }
    //! \returns The dimension of the elements.
    [[nodiscard]] IDimension *entityDimension() const override
    {
        return identifierDimension();
    }

  private:
    std::shared_ptr<Shape> m_shape; //!< Shared by the outputs on it.
    MeshLocation m_location;        //!< What the elements are on it.
};

/*!
 * \brief An output on the edges or nodes of a network, a mesh without faces.
 */
class NetworkOutput : public IdBasedOutputDouble,
                      public virtual HydroCouple::Spatial::IGeometryComponentDataItem
{
  public:
    //! Creates the output as MeshOutput does.
    NetworkOutput(std::string_view id, const std::vector<std::string> &names,
                  Quantity *quantity, IModelComponent *component,
                  std::shared_ptr<Shape> shape, MeshLocation location)
      : IdBasedOutputDouble(id, names, quantity, component),
        m_shape(std::move(shape)), m_location(location)
    {
    }

    //! \returns LineString for edges, Point for nodes.
    [[nodiscard]] HydroCouple::Spatial::IGeometry::GeometryType
    geometryType() const override
    {
        using Type = HydroCouple::Spatial::IGeometry::GeometryType;
        return m_location == MeshLocation::Edge ? Type::LineString
                                                : Type::Point;
    }
    //! \returns How many edges or nodes there are.
    [[nodiscard]] int64_t geometryCount() const override
    {
        return static_cast<int64_t>(parts().size());
    }
    //! \returns The line or the point of the element \p index.
    [[nodiscard]] HydroCouple::Spatial::IGeometry *
    geometry(int64_t index) const override
    {
        return parts().at(static_cast<size_t>(index)).get();
    }
    //! \returns The dimension of the elements.
    [[nodiscard]] IDimension *geometryDimension() const override
    {
        return identifierDimension();
    }
    //! \returns The box around the network.
    [[nodiscard]] HydroCouple::Spatial::IEnvelope *envelope() const override
    {
        return &m_shape->envelope;
    }

  private:
    //! \returns The lines or the points.
    [[nodiscard]] const std::vector<
        std::unique_ptr<SDK::Spatial::GeometryAdapter>> &
    parts() const
    {
        return m_location == MeshLocation::Edge ? m_shape->edges
                                                : m_shape->nodes;
    }

    std::shared_ptr<Shape> m_shape; //!< Shared by the outputs on it.
    MeshLocation m_location;        //!< Edge or Node.
};

// ── The component ─────────────────────────────────────────────────────────

/*!
 * \brief Time series from files, on a clock.
 *
 * A HydroCouple::Temporal::ITimeModelComponent on the SDK's
 * AbstractModelComponent. Once initialized the outputs hold the values of
 * `start_time`, and each update() moves one `time_step` on, until
 * `end_time`. Give it the time step of the component it feeds, so that the
 * two stand at the same time.
 *
 * Every output is a rank-1 Float64 item with one value per element, in the
 * order of the file and with the elements' names (IIdBasedComponentDataItem).
 * Outputs on a mesh also carry the mesh (IPolyhedralSurfaceComponentDataItem)
 * and outputs on a network its lines or points (IGeometryComponentDataItem).
 *
 * What a file offers:
 *
 * | File | Outputs |
 * | --- | --- |
 * | Table, `columns` = `quantities` | One per column, with one value |
 * | Table, `columns` = `elements` | One, named after the file, with a value per column |
 * | NetCDF | One per variable over time, or over time and one more dimension |
 *
 * See Table and NetcdfFile for how the files are read. Without `fields`
 * everything a file offers becomes an output and what cannot is named in the
 * message of prepare(); with `fields`, only what it lists.
 *
 * At a time the file holds, an output has the file's value. Between two
 * times it follows a straight line, or keeps the earlier value with
 * `interpolation` = `previous`. Nothing is made up in silence: a time
 * outside the file and a missing value stop the run with the file, the
 * element and the time, unless `ends`, `largest_gap` or `missing` allow
 * them.
 *
 * Ownership: it creates its arguments and outputs with `new` and only
 * registers them with the base class, which lists but never deletes them.
 * It is driven from one thread at a time.
 */
class TimeSeriesProviderComponent
    : public AbstractModelComponent,
      public virtual HydroCouple::Temporal::ITimeModelComponent
{
  public:
    /*!
     * \brief Creates the component in the Created state.
     * \param[in] id The instance ID; the info passes
     *               `timeseriesprovider.instance`.
     */
    explicit TimeSeriesProviderComponent(std::string_view id)
      : AbstractModelComponent(id, "Time Series from Files")
    {
    }

    /*!
     * \brief Checks what a run needs beyond what initialize() checked.
     * \returns "No files: set the source argument" when that applies. The
     *          status is then Invalid, else Valid.
     */
    std::vector<std::string> validate() override
    {
        setStatus(ComponentStatus::Validating);
        std::vector<std::string> problems;
        if (m_series.empty())
            problems.emplace_back("No files: set the source argument");
        setStatus(problems.empty() ? ComponentStatus::Valid
                                   : ComponentStatus::Invalid);
        return problems;
    }

    /*!
     * \brief Writes the values of the start time to the outputs.
     *
     * Moves to Updated with a message that gives the number of outputs, the
     * time they cover and what was left out. Moves to Failed when a value
     * is missing or cannot be read.
     */
    void prepare() override
    {
        setStatus(ComponentStatus::Preparing);
        m_step = 0;
        std::string message;
        if (!sample(message))
        {
            setStatus(ComponentStatus::Failed, message);
            return;
        }
        message = std::to_string(m_series.size()) + " outputs, " +
                  dateTimeText(m_start) + " to " + dateTimeText(m_end);
        if (!m_leftOut.empty())
            message += "; left out: " + m_leftOut;
        setStatus(ComponentStatus::Updated, message);
    }

    /*!
     * \brief Moves one time step on and writes that time's values.
     *
     * Reports Updated with the message "stepped", or Done once the time has
     * reached `end_time`. Moves to Failed as prepare() does.
     */
    void update(const std::vector<IOutput *> &requiredOutputs = {}) override
    {
        setStatus(ComponentStatus::Updating);
        ++m_step;
        std::string message;
        if (!sample(message))
        {
            setStatus(ComponentStatus::Failed, message);
            return;
        }
        updateOutputValues(requiredOutputs);
        setStatus(m_step >= m_steps ? ComponentStatus::Done
                                    : ComponentStatus::Updated,
                  "stepped");
    }

    //! Closes the files and moves through Finishing to Finished.
    void finish() override
    {
        setStatus(ComponentStatus::Finishing);
        m_series.clear();
        m_sources.clear();
        setStatus(ComponentStatus::Finished);
    }

    //! \returns The time the outputs hold.
    [[nodiscard]] HydroCouple::Temporal::IDateTime *
    currentDateTime() const override
    {
        return const_cast<SDK::Temporal::TimeData *>(&m_current);
    }

    //! \returns `start_time` to the last time step.
    [[nodiscard]] HydroCouple::Temporal::ITimeSpan *
    simulationPeriod() const override
    {
        return const_cast<SDK::Temporal::TimeSpan *>(&m_period);
    }

    //! \returns The time the next update() moves to; the current time once
    //!          the run has reached its end.
    [[nodiscard]] double nextDateTimeJulianDay() const override
    {
        return timeOf(std::min(m_step + 1, m_steps));
    }

  protected:
    /*!
     * \brief Creates the arguments with their defaults.
     *
     * | Argument | Default | Meaning |
     * | --- | --- | --- |
     * | `source` | empty | The files, one or more; relative names start from the component's reference directory |
     * | `source_format` | auto | `csv`, `w2` (CE-QUAL-W2), `swmm` or `netcdf`; `auto` goes by the ending: .csv and .txt, .npt, .dat, .nc |
     * | `columns` | quantities | What the columns of a table are: `quantities`, or the `elements` of one quantity |
     * | `fields` | empty | What to hand out: a row each with the output's ID, the name in the file (the same when empty; with the file's name and a colon before it where two files share it), the unit of the output, and a factor and a number to add, as value x factor + number |
     * | `day_one` | empty | The date that the day number 1 stands for in a table that counts days; for CE-QUAL-W2 the first of January of its first year |
     * | `time_shift` | 0 | Seconds added to the files' times, such as 3600 when the file's clock is an hour behind the model's |
     * | `missing_value` | none | A number that stands for a missing value, such as -9999 |
     * | `start_time`, `end_time` | empty | The run, as "YYYY-MM-DD HH:MM" or "MM/DD/YYYY HH:MM"; the time that all the series cover when empty |
     * | `time_step` | none | Seconds between output times; the files' own step when not given and the same throughout |
     * | `interpolation` | linear | Between two times of a file: `linear`, or `previous` for the earlier value |
     * | `ends` | refuse | Outside the times of a file: `refuse`, or `hold` its first and last values |
     * | `largest_gap` | none | The longest time, in seconds, that may lie between the values a result is made from. When given, missing values are filled across up to that time, and lines that lie further apart count as missing between them. When not given, a missing value stays missing |
     * | `missing` | refuse | What becomes of a value that stays missing: `refuse`, or `pass` it on as NaN |
     */
    void createArguments() override
    {
        m_text.reset(Quantity::unitLess("Text"));
        m_number.reset(Quantity::unitLess("Number"));
        m_secondsUnit.reset(Unit::timeInSeconds());
        m_seconds = std::make_unique<Quantity>("Time", typeid(double),
                                               m_secondsUnit.get());

        auto text = [this](const char *id, const char *caption,
                           ValueDefinition *definition, const char *value) {
            auto *argument = new Argument1DString(id, &m_scalarDimension, 1,
                                                  definition, this);
            argument->setCaption(caption);
            (*argument)[0] = std::string(value);
            argument->setIsOptional(true);
            addArgument(argument);
            return argument;
        };
        auto choice = [&](const char *id, const char *caption,
                          std::vector<std::string> values) {
            m_choices.push_back(std::make_unique<Quality>(caption, values));
            return text(id, caption, m_choices.back().get(),
                        values.front().c_str());
        };
        auto number = [this](const char *id, const char *caption,
                             Quantity *quantity, double value) {
            auto *argument = new Argument1DDouble(id, &m_scalarDimension, 1,
                                                  quantity, this);
            argument->setCaption(caption);
            (*argument)[0] = value;
            argument->setIsOptional(true);
            addArgument(argument);
            return argument;
        };

        m_choices.clear();
        m_sourceArgument = new FilesArgument("source", &m_fileDimension,
                                             m_text.get(), this);
        m_sourceArgument->setCaption("Files");
        addArgument(m_sourceArgument);
        m_formatArgument = choice("source_format", "Format of the files",
                                  {"auto", "csv", "w2", "swmm", "netcdf"});
        m_columnsArgument =
            choice("columns", "What the columns of a table are",
                   {"quantities", "elements"});
        m_fieldsArgument = new Argument2DString(
            "fields", &m_fieldDimension, &m_settingDimension, 1, kSettings,
            m_text.get(), this);
        m_fieldsArgument->setCaption("What to hand out");
        m_fieldsArgument->setDescription(
            "One row per output: its ID, the name in the file, the unit, a "
            "factor, and a number to add. Empty: everything.");
        m_fieldsArgument->setIsOptional(true);
        addArgument(m_fieldsArgument);
        m_dayOneArgument =
            text("day_one", "Date of the day number 1", m_text.get(), "");
        m_shiftArgument = number("time_shift", "Added to the files' times",
                                 m_seconds.get(), 0.0);
        m_missingValueArgument =
            number("missing_value", "Number that stands for a missing value",
                   m_number.get(), kNaN);
        m_startArgument = text("start_time", "Start", m_text.get(), "");
        m_endArgument = text("end_time", "End", m_text.get(), "");
        m_stepArgument =
            number("time_step", "Time step", m_seconds.get(), kNaN);
        m_methodArgument = choice("interpolation", "Between two times",
                                  {"linear", "previous"});
        m_endsArgument =
            choice("ends", "Outside the files' times", {"refuse", "hold"});
        m_gapArgument = number("largest_gap", "Longest gap to fill",
                               m_seconds.get(), kNaN);
        m_missingArgument =
            choice("missing", "Values that stay missing", {"refuse", "pass"});
    }

    /*!
     * \brief Opens the files, picks the series, and sets the clock.
     *
     * Tables are read whole; of a NetCDF file only what it holds and its
     * times. Without files the component is valid and has no outputs: a host
     * initializes components just to see what they are.
     * \param[out] message Why the arguments were refused, or cleared.
     * \returns false when they were refused.
     */
    bool initializeArguments(std::string &message) override
    {
        m_sources.clear();
        m_series.clear();
        m_shapes.clear();
        m_leftOut.clear();
        m_previous = (*m_methodArgument)[0] == "previous";
        m_hold = (*m_endsArgument)[0] == "hold";
        m_pass = (*m_missingArgument)[0] == "pass";
        m_gap = (*m_gapArgument)[0] / kDay;
        m_missingValue = (*m_missingValueArgument)[0];
        for (Argument1DString *argument :
             {m_formatArgument, m_columnsArgument, m_methodArgument,
              m_endsArgument, m_missingArgument})
            if (!isChoice(*argument, message))
                return false;
        if (m_gap <= 0.0)
        {
            message = "largest_gap must be above 0";
            return false;
        }

        double dayOne = kNaN;
        if (const std::string text = trimmed((*m_dayOneArgument)[0]);
            !text.empty() && !parseDateTime(text, dayOne))
        {
            message = "day_one: \"" + text + "\" is not a date";
            return false;
        }
        for (int i = 0; i < m_sourceArgument->length(); ++i)
        {
            const std::string path = trimmed((*m_sourceArgument)[i]);
            if (!path.empty() && !openSource(path, dayOne, message))
                return false;
        }
        if (m_sources.empty())
        {
            setPeriod(0.0, 0.0);
            message.clear();
            return true;
        }
        if (!chooseSeries(message) || !setClock(message))
            return false;
        message.clear();
        return true;
    }

    //! It has no inputs.
    void createInputs() override {}

    /*!
     * \brief Creates the outputs, each on the mesh its values are on, with
     *        the values of the start time.
     *
     * A component that takes them may read its inputs in its own prepare(),
     * and a host may prepare it first, so the values must not wait for
     * prepare() here. Where they cannot be had the output holds NaN, and
     * prepare() says why.
     */
    void createOutputs() override
    {
        m_units.clear();
        m_quantities.clear();
        for (Series &series : m_series)
        {
            const Field &field = series.source->fields[series.field];
            m_units.push_back(std::make_unique<Unit>(
                series.unitText.empty() ? "1" : series.unitText,
                series.unit.factor, series.unit.offset));
            m_units.back()->setSymbol(m_units.back()->caption());
            for (const auto &[axis, power] : series.unit.powers)
                m_units.back()->dimensionsInternal()->setPower(axis, power);
            m_quantities.push_back(std::make_unique<Quantity>(
                series.id, typeid(double), m_units.back().get()));
            Quantity *quantity = m_quantities.back().get();
            if (!series.shape)
                series.output = new IdBasedOutputDouble(
                    series.id, field.elements, quantity, this);
            else if (series.shape->mesh.faceCount() > 0)
                series.output =
                    new MeshOutput(series.id, field.elements, quantity, this,
                                   series.shape, field.location);
            else
                series.output =
                    new NetworkOutput(series.id, field.elements, quantity,
                                      this, series.shape, field.location);
            series.output->setCaption(series.id);
            series.output->setDescription(field.name + " of " +
                                          series.source->file());
            for (size_t e = 0; e < field.elements.size(); ++e)
                (*series.output)[static_cast<int>(e)] = kNaN;
            addOutput(series.output);
        }
        std::string reason;
        (void)sample(reason);
    }

    //! Closes what a failed initialization opened.
    void initializeFailureCleanUp() override
    {
        m_series.clear();
        m_sources.clear();
        m_shapes.clear();
    }

  private:
    static constexpr int kSettings = 5; //!< Columns of `fields`.

    //! One output and where its values come from.
    struct Series
    {
        std::string id;           //!< Of the output.
        Source *source = nullptr; //!< The file; borrowed.
        size_t field = 0;         //!< Position in the file's fields.
        double factor = 1.0;      //!< Takes the file's values to the output's unit.
        double add = 0.0;         //!< Added after the factor.
        UnitMeaning unit;         //!< Of the output.
        std::string unitText;     //!< As spelled.
        std::shared_ptr<Shape> shape;          //!< Null when on no mesh.
        IdBasedOutputDouble *output = nullptr; //!< Listed by the base class.
        //! Rows of the file in use, by their position in time, in the
        //! output's unit.
        std::map<size_t, std::vector<double>> rows;
    };

    //! Checks that an argument with a list of choices holds one of them.
    static bool isChoice(Argument1DString &argument, std::string &message)
    {
        const auto *quality =
            dynamic_cast<const Quality *>(argument.valueDefinition());
        std::string choices;
        for (const auto &category : quality->categories())
        {
            const std::string name = std::any_cast<std::string>(category);
            if (argument[0] == name)
                return true;
            choices += (choices.empty() ? "" : ", ") + name;
        }
        message = argument.id() + ": \"" + argument[0] +
                  "\" is not one of: " + choices;
        return false;
    }

    /*!
     * \brief Opens one file.
     * \param[in]  path    As given; a relative one starts from the folder
     *                     referenceDirectory(), where the host set one.
     * \param[in]  dayOne  Julian day of the day number 1; NaN when not given.
     * \param[out] message Why it was refused.
     * \returns false when it was refused.
     */
    bool openSource(std::string path, double dayOne, std::string &message)
    {
        if (!referenceDirectory().empty() && IO::uriScheme(path).empty())
            path = (std::filesystem::path(referenceDirectory()) / path)
                       .string();
        std::string format = (*m_formatArgument)[0];
        if (format == "auto")
        {
            static const std::map<std::string, std::string> endings = {
                {".csv", "csv"},  {".txt", "csv"},    {".npt", "w2"},
                {".dat", "swmm"}, {".nc", "netcdf"}};
            const auto found = endings.find(
                lowered(std::filesystem::path(path).extension().string()));
            if (found == endings.end())
            {
                message = path + ": its ending does not tell its format; set "
                                 "source_format";
                return false;
            }
            format = found->second;
        }
        if (format == "netcdf")
        {
            auto file = std::make_unique<NetcdfFile>();
            if (!file->open(path, message))
                return false;
            m_sources.push_back(std::move(file));
        }
        else
        {
            auto table = std::make_unique<Table>();
            if (!table->open(path, format,
                             (*m_columnsArgument)[0] == "elements", dayOne,
                             message))
                return false;
            m_sources.push_back(std::move(table));
        }
        Source &source = *m_sources.back();
        if (source.fields.empty())
        {
            message = source.file() + " holds no series that can be used";
            for (const auto &[name, reason] : source.leftOut)
                message += "; " + name + ": " + reason;
            return false;
        }
        const double shift = (*m_shiftArgument)[0] / kDay;
        if (shift != 0.0)
        {
            // Fields that share their times keep sharing them.
            std::map<const void *, std::shared_ptr<const std::vector<double>>>
                moved;
            for (Field &field : source.fields)
            {
                auto &times = moved[field.times.get()];
                if (!times)
                {
                    auto copy =
                        std::make_shared<std::vector<double>>(*field.times);
                    for (double &time : *copy)
                        time += shift;
                    times = copy;
                }
                field.times = times;
            }
        }
        return true;
    }

    //! Makes the series, all or those of `fields`.
    bool chooseSeries(std::string &message)
    {
        std::set<std::string> ids;
        auto add = [&](Series series) {
            if (!ids.insert(series.id).second)
            {
                message = "Two outputs are called \"" + series.id +
                          "\"; give them their own IDs in fields, with the "
                          "names in the files as file:name";
                return false;
            }
            if (!place(series, message))
                return false;
            m_series.push_back(std::move(series));
            return true;
        };

        bool listed = false;
        for (int r = 0; r < m_fieldsArgument->iLength(); ++r)
        {
            std::string cells[kSettings];
            bool any = false;
            if (m_fieldsArgument->jLength() > kSettings)
            {
                message = "fields has more than " +
                          std::to_string(kSettings) + " columns";
                return false;
            }
            for (int c = 0; c < m_fieldsArgument->jLength(); ++c)
            {
                cells[c] = trimmed((*m_fieldsArgument)(r, c));
                any = any || !cells[c].empty();
            }
            if (!any)
                continue;
            listed = true;
            Series series;
            series.id = cells[0].empty() ? cells[1] : cells[0];
            if (!find(cells[1].empty() ? cells[0] : cells[1], series,
                      message) ||
                !convert(series, cells[2], cells[3], cells[4], message) ||
                !add(std::move(series)))
                return false;
        }
        if (listed)
            return true;

        auto leaveOut = [this](const std::string &name,
                               const std::string &reason) {
            m_leftOut += (m_leftOut.empty() ? "" : ", ") + name + " (" +
                         reason + ")";
        };
        for (const auto &source : m_sources)
        {
            for (const auto &[name, reason] : source->leftOut)
                leaveOut(name, reason);
            for (size_t f = 0; f < source->fields.size(); ++f)
            {
                Series series;
                series.id = source->fields[f].name;
                series.source = source.get();
                series.field = f;
                std::string reason;
                if (!convert(series, "", "", "", reason))
                    leaveOut(series.id, reason);
                else if (!add(std::move(series)))
                    return false;
            }
        }
        if (m_series.empty())
            message = "The files hold no series that can be used: " +
                      m_leftOut;
        return !m_series.empty();
    }

    //! Finds a field by its name, or by the file's name, a colon and its name.
    bool find(const std::string &name, Series &series,
              std::string &message) const
    {
        for (const auto &source : m_sources)
            for (size_t f = 0; f < source->fields.size(); ++f)
            {
                const std::string &own = source->fields[f].name;
                if (name != own && name != source->stem() + ":" + own)
                    continue;
                if (series.source)
                {
                    message = "\"" + name + "\" is in " +
                              series.source->file() + " and in " +
                              source->file() + "; write it as file:name";
                    return false;
                }
                series.source = source.get();
                series.field = f;
            }
        if (series.source)
            return true;
        message = "No file holds \"" + name + "\"";
        for (const auto &source : m_sources)
            for (const auto &[left, reason] : source->leftOut)
                if (left == name)
                    message = source->file() + ": \"" + name +
                              "\" cannot be used: " + reason;
        return false;
    }

    /*!
     * \brief Settles the unit of a series and how its values are turned.
     *
     * With a factor or a number to add, these give the values in \p unit.
     * Without, values are turned from the file's own unit into \p unit;
     * where the file gives none, \p unit says what they are.
     */
    static bool convert(Series &series, const std::string &unit,
                        const std::string &factor, const std::string &add,
                        std::string &message)
    {
        const std::string &own = series.source->fields[series.field].unit;
        series.unitText = unit.empty() ? own : unit;
        if (!parseUnit(series.unitText, series.unit))
        {
            message = series.id + ": the unit \"" + series.unitText +
                      "\" is not known";
            return false;
        }
        if ((!factor.empty() && !parseNumber(factor, series.factor)) ||
            (!add.empty() && !parseNumber(add, series.add)))
        {
            message = series.id + ": \"" + factor + "\" and \"" + add +
                      "\" must be numbers";
            return false;
        }
        UnitMeaning from;
        if (!factor.empty() || !add.empty() || own.empty() || unit.empty() ||
            !parseUnit(own, from))
            return true;
        if (from.powers != series.unit.powers)
        {
            message = series.id + ": \"" + own + "\" cannot be turned into \"" +
                      unit + "\"";
            return false;
        }
        series.factor = from.factor / series.unit.factor;
        series.add = (from.offset - series.unit.offset) / series.unit.factor;
        return true;
    }

    //! Finds the mesh a series is on and names its elements.
    bool place(Series &series, std::string &message)
    {
        Field &field = series.source->fields[series.field];
        if (!field.mesh.empty())
        {
            auto &shape = m_shapes[{series.source, field.mesh}];
            if (!shape)
            {
                shape = std::make_shared<Shape>();
                if (!IO::readUGRIDMesh(series.source->path, field.mesh,
                                       shape->mesh, message))
                {
                    message = series.source->file() + ": " + message;
                    return false;
                }
                if (shape->mesh.faceCount() == 0)
                    draw(*shape);
            }
            const IO::MeshDefinition &mesh = shape->mesh;
            const int64_t count =
                field.location == MeshLocation::Face   ? mesh.faceCount()
                : field.location == MeshLocation::Edge ? mesh.edgeCount()
                                                       : mesh.nodeCount();
            if (count != static_cast<int64_t>(field.elements.size()))
            {
                message = series.source->file() + ": " + field.name +
                          " has " + std::to_string(field.elements.size()) +
                          " values where the mesh \"" + field.mesh +
                          "\" has " + std::to_string(count) + " places";
                return false;
            }
            if (field.location == MeshLocation::Edge &&
                !mesh.edgeIds.empty())
                field.elements = mesh.edgeIds;
            series.shape = shape;
        }
        std::set<std::string> names;
        for (const std::string &name : field.elements)
            if (!names.insert(name).second)
            {
                message = series.source->file() + ": two elements of " +
                          field.name + " are called \"" + name + "\"";
                return false;
            }
        return true;
    }

    //! Makes the lines and the points of a network.
    static void draw(Shape &shape)
    {
        const IO::MeshDefinition &mesh = shape.mesh;
        SDK::Spatial::Envelope around;
        for (size_t n = 0; n < mesh.nodeX.size(); ++n)
        {
            const SDK::Spatial::Point point(mesh.nodeX[n], mesh.nodeY[n]);
            shape.nodes.push_back(std::make_unique<SDK::Spatial::PointAdapter>(
                point, std::to_string(n), static_cast<int64_t>(n)));
            around.expandToInclude(point);
        }
        for (size_t e = 0; e < mesh.edgeNodes.size(); ++e)
        {
            SDK::Spatial::LineString line;
            if (mesh.edgeLineOffsets.empty())
                for (const int64_t n : mesh.edgeNodes[e])
                    line.addPoint({mesh.nodeX[static_cast<size_t>(n)],
                                   mesh.nodeY[static_cast<size_t>(n)]});
            else
                for (int64_t k = mesh.edgeLineOffsets[e];
                     k < mesh.edgeLineOffsets[e + 1]; ++k)
                    line.addPoint({mesh.edgeLineX[static_cast<size_t>(k)],
                                   mesh.edgeLineY[static_cast<size_t>(k)]});
            around.expandToInclude(line.envelope());
            shape.edges.push_back(
                std::make_unique<SDK::Spatial::LineStringAdapter>(
                    line,
                    mesh.edgeIds.empty() ? std::to_string(e) : mesh.edgeIds[e],
                    static_cast<int64_t>(e)));
        }
        shape.envelope.setEnvelope(around);
    }

    //! Settles the start, the end and the time step.
    bool setClock(std::string &message)
    {
        double first = -std::numeric_limits<double>::infinity();
        double last = std::numeric_limits<double>::infinity();
        for (const Series &series : m_series)
        {
            const auto &times = *series.source->fields[series.field].times;
            first = std::max(first, times.front());
            last = std::min(last, times.back());
        }
        for (auto [argument, time] :
             {std::pair{m_startArgument, &first},
              std::pair{m_endArgument, &last}})
            if (const std::string text = trimmed((*argument)[0]);
                !text.empty() && !parseDateTime(text, *time))
            {
                message = argument->id() + ": \"" + text +
                          "\" does not read as YYYY-MM-DD HH:MM or "
                          "MM/DD/YYYY HH:MM";
                return false;
            }
        if (!(last >= first))
        {
            message = "The run would end, " + dateTimeText(last) +
                      ", before it starts, " + dateTimeText(first);
            return false;
        }
        m_timeStep = (*m_stepArgument)[0];
        if (std::isnan(m_timeStep) && !ownStep(m_timeStep))
        {
            message = "time_step must be given: the times of the files are "
                      "not all the same step apart";
            return false;
        }
        if (!(m_timeStep > 0.0))
        {
            message = "time_step must be above 0";
            return false;
        }
        setPeriod(first, last);
        return true;
    }

    /*!
     * \brief Finds the step that all times of all series are apart.
     * \param[out] step Seconds; a day when no series has two times.
     * \returns false when they are not all the same step apart.
     */
    [[nodiscard]] bool ownStep(double &step) const
    {
        step = kNaN;
        std::set<const void *> seen;
        for (const Series &series : m_series)
        {
            const auto &times = *series.source->fields[series.field].times;
            if (!seen.insert(&times).second)
                continue;
            for (size_t i = 1; i < times.size(); ++i)
            {
                const double apart = (times[i] - times[i - 1]) * kDay;
                if (std::isnan(step))
                    // To the millisecond, as the times themselves are.
                    step = std::round(apart * 1000.0) / 1000.0;
                if (std::abs(apart - step) > 0.001)
                    return false;
            }
        }
        if (std::isnan(step))
            step = kDay;
        return true;
    }

    //! Sets the clock to \p start, with the whole steps up to \p end.
    void setPeriod(double start, double end)
    {
        m_start = start;
        m_step = 0;
        m_steps = static_cast<long>(
            std::floor((end - start + kSame) * kDay / m_timeStep));
        m_end = timeOf(m_steps);
        m_current.setJulianDay(m_start);
        m_period.setJulianDay(m_start);
        m_period.setDuration(m_end - m_start);
    }

    //! \returns The Julian day after \p step time steps.
    [[nodiscard]] double timeOf(long step) const
    {
        return m_start + static_cast<double>(step) * m_timeStep / kDay;
    }

    //! Sets the clock and every output to the current step.
    bool sample(std::string &message)
    {
        m_current.setJulianDay(timeOf(m_step));
        for (Series &series : m_series)
            if (!sample(series, m_current.julianDay(), message))
                return false;
        return true;
    }

    /*!
     * \brief The values of a series at one of the file's times.
     * \param[in,out] series  Keeps the row for the next step.
     * \param[in]     time    Position in the file's times.
     * \param[out]    message Why it could not be read.
     * \returns The row in the output's unit, NaN where missing; null when it
     *          could not be read.
     */
    const std::vector<double> *row(Series &series, size_t time,
                                   std::string &message) const
    {
        const auto [entry, fresh] = series.rows.try_emplace(time);
        if (fresh)
        {
            if (!series.source->row(series.field, time, entry->second,
                                    message))
            {
                series.rows.erase(entry);
                return nullptr;
            }
            for (double &value : entry->second)
                value = value == m_missingValue
                            ? kNaN
                            : value * series.factor + series.add;
        }
        return &entry->second;
    }

    /*!
     * \brief Sets an output to the values of a time.
     *
     * A value comes from the last one at or before the time and, unless the
     * file holds the time itself or `interpolation` is `previous`, the first
     * one after it. Missing ones are passed over as far as `largest_gap`
     * reaches.
     * \param[in,out] series  The series.
     * \param[in]     time    Julian day.
     * \param[out]    message What is missing, or why reading failed.
     * \returns false when the output could not be set.
     */
    bool sample(Series &series, double time, std::string &message) const
    {
        const Field &field = series.source->fields[series.field];
        const std::vector<double> &times = *field.times;
        auto refuse = [&](const std::string &what) {
            message = series.source->file() + ": " + field.name + " " + what +
                      " at " + dateTimeText(time);
            return false;
        };
        if (time < times.front() - kSame || time > times.back() + kSame)
        {
            if (!m_hold)
                return refuse("has no values");
            time = std::clamp(time, times.front(), times.back());
        }
        // The last time at or before this one.
        const size_t low = static_cast<size_t>(
            std::upper_bound(times.begin(), times.end(), time + kSame) -
            times.begin() - 1);
        const bool fill = !std::isnan(m_gap);
        size_t oldest = low;
        for (size_t e = 0; e < field.elements.size(); ++e)
        {
            double value = kNaN;
            // The value before, or at, this time.
            size_t a = low;
            const std::vector<double> *before = row(series, a, message);
            while (before && std::isnan((*before)[e]) && fill && a > 0 &&
                   time - times[a - 1] <= m_gap + kSame)
                before = row(series, --a, message);
            if (!before)
                return false;
            oldest = std::min(oldest, a);
            const double from = (*before)[e];
            if (std::abs(time - times[a]) <= kSame)
                value = from;
            else if (m_previous)
                value = fill && time - times[a] > m_gap + kSame ? kNaN : from;
            else if (!std::isnan(from) && low + 1 < times.size())
            {
                size_t b = low + 1;
                const std::vector<double> *after = row(series, b, message);
                while (after && std::isnan((*after)[e]) && fill &&
                       b + 1 < times.size() &&
                       times[b + 1] - times[a] <= m_gap + kSame)
                    after = row(series, ++b, message);
                if (!after)
                    return false;
                if (!fill || times[b] - times[a] <= m_gap + kSame)
                {
                    const double part =
                        (time - times[a]) / (times[b] - times[a]);
                    value = from * (1.0 - part) + (*after)[e] * part;
                }
            }
            if (std::isnan(value) && !m_pass)
                return refuse(field.elements.size() > 1
                                  ? "of \"" + field.elements[e] +
                                        "\" has no value"
                                  : "has no value");
            (*series.output)[static_cast<int>(e)] = value;
        }
        series.rows.erase(series.rows.begin(),
                          series.rows.lower_bound(oldest));
        return true;
    }

    Dimension m_scalarDimension{"scalar", "One value"};  //!< Of the single arguments.
    Dimension m_fileDimension{"file", "Files"};          //!< Of `source`.
    Dimension m_fieldDimension{"field", "Outputs"};      //!< Rows of `fields`.
    Dimension m_settingDimension{"setting", "Output, name in the file, unit, factor, number to add"}; //!< Columns of `fields`.
    std::unique_ptr<Quantity> m_text;    //!< Of arguments that are text.
    std::unique_ptr<Quantity> m_number;  //!< Of arguments that are numbers.
    std::unique_ptr<Unit> m_secondsUnit; //!< Of `m_seconds`.
    std::unique_ptr<Quantity> m_seconds; //!< Of arguments that are times.
    std::vector<std::unique_ptr<Quality>> m_choices; //!< Of arguments with choices.

    // The arguments, listed by the base class.
    FilesArgument *m_sourceArgument = nullptr;          //!< `source`.
    Argument1DString *m_formatArgument = nullptr;       //!< `source_format`.
    Argument1DString *m_columnsArgument = nullptr;      //!< `columns`.
    Argument2DString *m_fieldsArgument = nullptr;       //!< `fields`.
    Argument1DString *m_dayOneArgument = nullptr;       //!< `day_one`.
    Argument1DDouble *m_shiftArgument = nullptr;        //!< `time_shift`.
    Argument1DDouble *m_missingValueArgument = nullptr; //!< `missing_value`.
    Argument1DString *m_startArgument = nullptr;        //!< `start_time`.
    Argument1DString *m_endArgument = nullptr;          //!< `end_time`.
    Argument1DDouble *m_stepArgument = nullptr;         //!< `time_step`.
    Argument1DString *m_methodArgument = nullptr;       //!< `interpolation`.
    Argument1DString *m_endsArgument = nullptr;         //!< `ends`.
    Argument1DDouble *m_gapArgument = nullptr;          //!< `largest_gap`.
    Argument1DString *m_missingArgument = nullptr;      //!< `missing`.

    bool m_previous = false;      //!< `interpolation` is `previous`.
    bool m_hold = false;          //!< `ends` is `hold`.
    bool m_pass = false;          //!< `missing` is `pass`.
    double m_gap = kNaN;          //!< `largest_gap`, days; NaN when not given.
    double m_missingValue = kNaN; //!< `missing_value`; NaN when not given.

    std::vector<std::unique_ptr<Source>> m_sources; //!< The open files.
    std::vector<Series> m_series;                   //!< One per output.
    //! The meshes in use, by file and name.
    std::map<std::pair<const Source *, std::string>, std::shared_ptr<Shape>>
        m_shapes;
    std::string m_leftOut; //!< What the files hold and no output has.
    std::vector<std::unique_ptr<Unit>> m_units;          //!< Of the outputs.
    std::vector<std::unique_ptr<Quantity>> m_quantities; //!< Of the outputs.

    double m_start = 0.0;     //!< Julian day.
    double m_end = 0.0;       //!< Julian day of the last step.
    double m_timeStep = kDay; //!< s.
    long m_steps = 0;         //!< Time steps from start to end.
    long m_step = 0;          //!< Time steps taken since prepare().
    SDK::Temporal::TimeData m_current{"Current time", 0.0};          //!< The time the outputs hold.
    SDK::Temporal::TimeSpan m_period{"Simulation period", 0.0, 0.0}; //!< Start to end.
};

/*!
 * \brief Metadata for TimeSeriesProviderComponent, and the factory for its
 *        instances.
 *
 * Published by HYDROCOUPLE_DECLARE_COMPONENT; the library owns it. Component
 * info ID `timeseriesprovider.component`, caption "Time Series from Files",
 * version 0.1.0, tags Provider and Time Series.
 */
class TimeSeriesProviderComponentInfo : public AbstractModelComponentInfo
{
  public:
    //! Sets the ID, caption, description, developer, version and tags.
    TimeSeriesProviderComponentInfo()
      : AbstractModelComponentInfo("timeseriesprovider.component")
    {
        setCaption("Time Series from Files");
        setDescription(
            "Time series from tables, CE-QUAL-W2 and SWMM files and NetCDF "
            "files, on a UGRID mesh or not, handed to other components a "
            "time step at a time, one value per element.");
        setDeveloper("HydroCouple");
        setVersion(TIMESERIESPROVIDER_VERSION);
        setTags({"Provider", "Time Series"});
    }

    /*!
     * \brief Creates a new instance in the Created state.
     * \returns An instance with ID `timeseriesprovider.instance`, owned by
     *          the caller, who destroys it before the library is unloaded.
     */
    std::unique_ptr<IModelComponent> createComponentInstance() override
    {
        return std::make_unique<TimeSeriesProviderComponent>(
            "timeseriesprovider.instance");
    }
};

} // namespace

HYDROCOUPLE_DECLARE_COMPONENT(TimeSeriesProviderComponentInfo)
