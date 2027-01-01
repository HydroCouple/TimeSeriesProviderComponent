// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Caleb Buahin

/*!
 * \file   text.h
 * \brief  Numbers, calendar times and units as files spell them.
 */

#ifndef TIMESERIESPROVIDER_TEXT_H
#define TIMESERIESPROVIDER_TEXT_H

#include "hydrocouplesdk/core/unit.h"
#include "hydrocouplesdk/temporal/timedata.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <map>
#include <string>

namespace timeseriesprovider {

//! Stands for a missing value.
inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
//! Seconds in a day.
inline constexpr double kDay = 86400.0;

//! \returns \p text without the white space at its two ends.
inline std::string trimmed(const std::string &text)
{
    const auto begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return {};
    return text.substr(begin, text.find_last_not_of(" \t\r\n") - begin + 1);
}

//! \returns \p text in lower case.
inline std::string lowered(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return text;
}

/*!
 * \brief Reads a whole text as one finite number.
 * \param[in]  text  The text; white space around it is ignored.
 * \param[out] value The number; left alone when false is returned.
 * \returns false when it is empty, not finite, or has anything else in it.
 */
inline bool parseNumber(const std::string &text, double &value)
{
    const std::string clean = trimmed(text);
    char *end = nullptr;
    const double read = std::strtod(clean.c_str(), &end);
    if (clean.empty() || end != clean.c_str() + clean.size() ||
        !std::isfinite(read))
        return false;
    value = read;
    return true;
}

/*!
 * \brief Reads a value of a table, which may be missing.
 * \param[in]  text  A number, or one of the spellings of "no value": empty,
 *                   `nan`, `na`, `n/a` and `null`, in any case.
 * \param[out] value The number, or NaN for a missing value.
 * \returns false when it is neither.
 */
inline bool parseValue(const std::string &text, double &value)
{
    if (parseNumber(text, value))
        return true;
    value = kNaN;
    const std::string word = lowered(trimmed(text));
    return word.empty() || word == "nan" || word == "na" || word == "n/a" ||
           word == "null";
}

/*!
 * \brief Reads a calendar date, with or without a time of day.
 *
 * The date is year, month, day ("2001-09-01", "2001/9/1") or month, day,
 * year ("09/01/2001"): the year is the part of four figures. The time of
 * day follows after a space or a "T" as "6:30", "06:30:00" or
 * "06:30:00.5"; "24:00" is the end of the day. A "Z" may close it. Anything
 * else, such as "PM" or an offset from universal time, is refused and not
 * skipped, because skipping it would move the time.
 * \param[in]  text      The text; white space around it is ignored.
 * \param[out] julianDay The time as a Julian day, on the clock of the text.
 * \returns false when the text is not such a time.
 */
inline bool parseDateTime(const std::string &text, double &julianDay)
{
    const std::string clean = trimmed(text);
    int first = 0, second = 0, third = 0, used = 0;
    char one = 0, two = 0;
    if (std::sscanf(clean.c_str(), "%d%c%d%c%d%n", &first, &one, &second, &two,
                    &third, &used) != 5 ||
        one != two || (one != '-' && one != '/'))
        return false;
    const bool yearFirst = first >= 1000;
    const int year = yearFirst ? first : third;
    const int month = yearFirst ? second : first;
    const int day = yearFirst ? third : second;
    static const int lengths[] = {31, 28, 31, 30, 31, 30,
                                  31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    if (year < 1000 || year > 9999 || month < 1 || month > 12 || day < 1 ||
        day > lengths[month - 1] + (leap && month == 2 ? 1 : 0))
        return false;

    int hour = 0, minute = 0;
    double seconds = 0.0;
    std::string rest = clean.substr(static_cast<size_t>(used));
    if (!rest.empty() && (rest.back() == 'Z' || rest.back() == 'z'))
        rest = trimmed(rest.substr(0, rest.size() - 1));
    if (!rest.empty())
    {
        int past = 0;
        if (rest[0] != ' ' && rest[0] != 'T')
            return false;
        rest = rest.substr(1);
        if (std::sscanf(rest.c_str(), "%2d:%2d%n", &hour, &minute, &past) != 2)
            return false;
        rest = rest.substr(static_cast<size_t>(past));
        if (!rest.empty() &&
            (rest[0] != ':' || !parseNumber(rest.substr(1), seconds)))
            return false;
    }
    if (hour < 0 || minute < 0 || minute > 59 || seconds < 0.0 ||
        seconds >= 60.0 ||
        hour > (minute == 0 && seconds == 0.0 ? 24 : 23))
        return false;
    julianDay = HydroCouple::SDK::Temporal::TimeData::gregorianToJulianDay(
                    year, month, day, 0, 0, 0.0) +
                (hour * 3600.0 + minute * 60.0 + seconds) / kDay;
    return true;
}

//! \returns A Julian day as "YYYY-MM-DD HH:MM:SS", to the nearest second.
inline std::string dateTimeText(double julianDay)
{
    int year = 0, month = 0, day = 0, hour = 0, minute = 0;
    double second = 0.0;
    HydroCouple::SDK::Temporal::TimeData::julianDayToGregorian(
        julianDay + 0.5 / kDay, year, month, day, hour, minute, second);
    char text[32];
    std::snprintf(text, sizeof text, "%04d-%02d-%02d %02d:%02d:%02d", year,
                  month, day, hour, minute, static_cast<int>(second));
    return text;
}

// ── Units ─────────────────────────────────────────────────────────────────

//! The axes a unit has powers on.
using Axis = HydroCouple::IUnitDimensions::FundamentalUnitDimension;

/*!
 * \brief What a unit is: value in SI units = factor x value + offset.
 */
struct UnitMeaning
{
    double factor = 1.0;            //!< To SI units.
    double offset = 0.0;            //!< To SI units, after the factor.
    std::map<Axis, double> powers;  //!< Of the axes it is not free of.
};

/*!
 * \brief The unit of a single name, without powers.
 * \param[in]  name    Such as `W`, `degC`, `percent`, `km`.
 * \param[out] meaning Receives it.
 * \returns false when the name is not known.
 */
inline bool namedUnit(const std::string &name, UnitMeaning &meaning)
{
    static const std::map<std::string, UnitMeaning> known = [] {
        constexpr double pi = 3.14159265358979323846;
        const std::map<Axis, double> none, length{{Axis::Length, 1}},
            volume{{Axis::Length, 3}}, mass{{Axis::Mass, 1}},
            time{{Axis::Time, 1}}, warmth{{Axis::Temperature, 1}},
            angle{{Axis::PlaneAngle, 1}}, flow{{Axis::Length, 3},
                                               {Axis::Time, -1}},
            force{{Axis::Mass, 1}, {Axis::Length, 1}, {Axis::Time, -2}},
            pressure{{Axis::Mass, 1}, {Axis::Length, -1}, {Axis::Time, -2}},
            energy{{Axis::Mass, 1}, {Axis::Length, 2}, {Axis::Time, -2}},
            power{{Axis::Mass, 1}, {Axis::Length, 2}, {Axis::Time, -3}};
        const UnitMeaning celsius{1.0, 273.15, warmth};
        const UnitMeaning fahrenheit{5.0 / 9.0, 273.15 - 160.0 / 9.0, warmth};
        std::map<std::string, UnitMeaning> units;
        auto add = [&units](std::initializer_list<const char *> names,
                            const UnitMeaning &unit) {
            for (const char *name : names)
                units[name] = unit;
        };
        add({"%", "percent"}, {0.01, 0.0, none});
        add({"m", "meter", "meters", "metre", "metres"}, {1.0, 0.0, length});
        add({"ft", "foot", "feet"}, {0.3048, 0.0, length});
        add({"in", "inch", "inches"}, {0.0254, 0.0, length});
        add({"mi", "mile", "miles"}, {1609.344, 0.0, length});
        add({"l", "L", "liter", "liters", "litre", "litres"},
            {0.001, 0.0, volume});
        add({"g", "gram", "grams"}, {0.001, 0.0, mass});
        add({"s", "sec", "second", "seconds"}, {1.0, 0.0, time});
        add({"min", "minute", "minutes"}, {60.0, 0.0, time});
        add({"h", "hr", "hour", "hours"}, {3600.0, 0.0, time});
        add({"d", "day", "days"}, {86400.0, 0.0, time});
        add({"K", "kelvin", "degK", "deg_K"}, {1.0, 0.0, warmth});
        add({"degC", "deg_C", "C", "\xC2\xB0""C", "celsius", "degree_Celsius",
             "degrees_Celsius", "degree_C", "degrees_C"},
            celsius);
        add({"degF", "deg_F", "F", "\xC2\xB0""F", "fahrenheit",
             "degree_Fahrenheit", "degrees_Fahrenheit", "degree_F",
             "degrees_F"},
            fahrenheit);
        add({"rad", "radian", "radians"}, {1.0, 0.0, angle});
        add({"deg", "degree", "degrees", "\xC2\xB0"}, {pi / 180.0, 0.0, angle});
        add({"N", "newton"}, {1.0, 0.0, force});
        add({"Pa", "pascal"}, {1.0, 0.0, pressure});
        add({"bar"}, {1.0e5, 0.0, pressure});
        add({"J", "joule", "joules"}, {1.0, 0.0, energy});
        add({"W", "watt", "watts"}, {1.0, 0.0, power});
        add({"cfs"}, {0.3048 * 0.3048 * 0.3048, 0.0, flow});
        add({"cms"}, {1.0, 0.0, flow});
        return units;
    }();
    static const std::map<std::string, double> prefixes = {
        {"n", 1e-9}, {"u", 1e-6}, {"\xC2\xB5", 1e-6}, {"m", 1e-3},
        {"c", 1e-2}, {"h", 1e2},  {"k", 1e3},         {"M", 1e6},
        {"G", 1e9}};
    // As spelled first, so that MJ and mJ stay apart; then in lower case.
    for (const std::string &spelling : {name, lowered(name)})
    {
        if (const auto found = known.find(spelling); found != known.end())
        {
            meaning = found->second;
            return true;
        }
        for (const auto &[prefix, factor] : prefixes)
        {
            if (spelling.rfind(prefix, 0) != 0)
                continue;
            static const char *const scalable[] = {"m", "g", "L", "l", "s",
                                                   "Pa", "bar", "J", "W", "N"};
            const std::string stem = spelling.substr(prefix.size());
            for (const char *unit : scalable)
                if (stem == unit)
                {
                    meaning = known.at(unit);
                    meaning.factor *= factor;
                    return true;
                }
        }
    }
    return false;
}

/*!
 * \brief Reads a unit such as "W m-2", "W/m2", "m3 s-1", "MJ/m^2/day",
 *        "degC" or "%".
 *
 * Names are put together with spaces, points or stars; a stroke divides by
 * the name after it. A power follows its name, with or without `^` or `**`.
 * Empty and "1" mean a plain number. An offset, as that of degC, counts only
 * when the name stands alone.
 * \param[in]  text    The text.
 * \param[out] meaning Receives the unit.
 * \returns false when a part of it is not known.
 */
inline bool parseUnit(const std::string &text, UnitMeaning &meaning)
{
    meaning = {};
    const std::string clean = trimmed(text);
    // "degrees C" is one name, not two.
    std::string joined = clean;
    std::replace(joined.begin(), joined.end(), ' ', '_');
    if (clean.empty() || namedUnit(joined, meaning))
        return true;

    bool divide = false;
    size_t at = 0;
    while (at < clean.size())
    {
        const char c = clean[at];
        if (c == ' ' || c == '*' || c == '.')
        {
            ++at;
            continue;
        }
        if (c == '/')
        {
            if (divide)
                return false;
            divide = true;
            ++at;
            continue;
        }
        UnitMeaning part;
        if (std::isdigit(static_cast<unsigned char>(c)))
        {
            char *end = nullptr;
            part.factor = std::strtod(clean.c_str() + at, &end);
            at = static_cast<size_t>(end - clean.c_str());
        }
        else
        {
            const size_t from = at;
            while (at < clean.size() &&
                   !std::strchr(" */.^+-0123456789", clean[at]))
                ++at;
            if (at == from ||
                !namedUnit(clean.substr(from, at - from), part))
                return false;
        }
        int power = 1;
        const size_t mark = clean.compare(at, 2, "**") == 0 ? 2
                            : clean.compare(at, 1, "^") == 0 ? 1
                                                             : 0;
        at += mark;
        if (mark > 0 ||
            (at < clean.size() &&
             (std::strchr("+-", clean[at]) ||
              std::isdigit(static_cast<unsigned char>(clean[at])))))
        {
            char *end = nullptr;
            power = static_cast<int>(
                std::strtol(clean.c_str() + at, &end, 10));
            if (end == clean.c_str() + at)
                return false;
            at = static_cast<size_t>(end - clean.c_str());
        }
        if (divide)
            power = -power;
        divide = false;
        meaning.factor *= std::pow(part.factor, power);
        for (const auto &[axis, each] : part.powers)
            meaning.powers[axis] += each * power;
    }
    std::erase_if(meaning.powers,
                  [](const auto &entry) { return entry.second == 0.0; });
    return !divide;
}

} // namespace timeseriesprovider

#endif // TIMESERIESPROVIDER_TEXT_H
