// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Caleb Buahin

/*!
 * \file   netcdffile.h
 * \brief  Time series from NetCDF files that follow the CF conventions, and
 *         UGRID where they are on a mesh.
 *
 * The NetCDF library is the SDK's own copy, called under the SDK's lock for
 * one operation at a time, as `iolibrarylock.h` asks. A component with a
 * copy of its own could not open a file that the SDK has open.
 */

#ifndef TIMESERIESPROVIDER_NETCDFFILE_H
#define TIMESERIESPROVIDER_NETCDFFILE_H

#include "source.h"

#include "hydrocouplesdk/io/iolibrarylock.h"

#include <netcdf.h>

#include <mutex>

namespace timeseriesprovider {

/*!
 * \brief A NetCDF file, read one time at a time.
 *
 * A variable can be used when it holds numbers over time, or over time and
 * one more dimension, in either order; further dimensions of length 1 do not
 * count. Its time is the coordinate variable of its time dimension, or the
 * one-dimensional variable along it whose unit reads "... since ...".
 * Packed values (`scale_factor`, `add_offset`) are unpacked. Values equal to
 * `_FillValue`, `missing_value` or the library's own fill value are missing.
 */
class NetcdfFile : public Source
{
  public:
    NetcdfFile() = default;
    NetcdfFile(const NetcdfFile &) = delete;
    NetcdfFile &operator=(const NetcdfFile &) = delete;
    //! Closes the file.
    ~NetcdfFile() override
    {
        if (m_file >= 0)
        {
            const std::lock_guard lock(HydroCouple::SDK::IO::ioLibraryMutex());
            nc_close(m_file);
        }
    }

    /*!
     * \brief Opens the file and finds what it offers. Values are read later.
     * \param[in]  name    Path of the file.
     * \param[out] message Why it was refused.
     * \returns false when it was refused.
     */
    [[nodiscard]] bool open(const std::string &name, std::string &message)
    {
        path = name;
        const std::lock_guard lock(HydroCouple::SDK::IO::ioLibraryMutex());
        int variables = 0;
        if (!good(nc_open(name.c_str(), NC_NOWRITE, &m_file), message))
        {
            m_file = -1;
            return false;
        }
        if (!good(nc_inq_nvars(m_file, &variables), message))
            return false;
        // The time of every dimension that has one.
        std::map<int, std::shared_ptr<const std::vector<double>>> times;
        std::set<int> clocks;
        std::set<std::string> bounds; // The variables with their intervals.
        for (int variable = 0; variable < variables; ++variable)
        {
            const std::vector<int> dimensions = dimensionsOf(variable);
            const std::string unit = text(variable, "units");
            if (dimensions.size() != 1 ||
                unit.find(" since ") == std::string::npos)
                continue;
            clocks.insert(variable);
            bounds.insert(text(variable, "bounds"));
            const int along = dimensions.front();
            if (times.contains(along) && nameOf(variable) != dimension(along))
                continue;
            auto read = std::make_shared<std::vector<double>>();
            if (!readTimes(variable, unit, *read, message))
            {
                message = file() + ", " + nameOf(variable) + ": " + message;
                return false;
            }
            times[along] = read;
        }
        for (int variable = 0; variable < variables; ++variable)
            if (!clocks.contains(variable) &&
                !bounds.contains(nameOf(variable)) &&
                !take(variable, times, message))
                return false;
        return true;
    }

    [[nodiscard]] bool row(size_t field, size_t time,
                           std::vector<double> &values,
                           std::string &message) override
    {
        const Packed &packed = m_packed[field];
        std::vector<size_t> start(packed.lengths.size(), 0);
        start[packed.time] = time;
        values.resize(fields[field].elements.size());
        {
            const std::lock_guard lock(HydroCouple::SDK::IO::ioLibraryMutex());
            if (!good(nc_get_vara_double(m_file, packed.variable, start.data(),
                                         packed.lengths.data(), values.data()),
                      message))
                return false;
        }
        for (double &value : values)
        {
            bool missing = !std::isfinite(value);
            for (const double none : packed.missing)
                missing = missing || value == none;
            value = missing ? kNaN : value * packed.scale + packed.offset;
        }
        return true;
    }

  private:
    //! How the values of a field lie in the file.
    struct Packed
    {
        int variable = -1;           //!< Its number.
        size_t time = 0;             //!< Which of its dimensions is time.
        std::vector<size_t> lengths; //!< Of one time's values.
        double scale = 1.0;          //!< `scale_factor`.
        double offset = 0.0;         //!< `add_offset`.
        std::vector<double> missing; //!< Packed values that stand for none.
    };

    //! Turns a code of the library into a message with the file's name.
    bool good(int code, std::string &message) const
    {
        if (code != NC_NOERR)
            message = file() + ": " + nc_strerror(code);
        return code == NC_NOERR;
    }

    //! \returns The name of a variable.
    [[nodiscard]] std::string nameOf(int variable) const
    {
        char name[NC_MAX_NAME + 1] = "";
        nc_inq_varname(m_file, variable, name);
        return name;
    }
    //! \returns The name of a dimension.
    [[nodiscard]] std::string dimension(int id) const
    {
        char name[NC_MAX_NAME + 1] = "";
        nc_inq_dimname(m_file, id, name);
        return name;
    }
    //! \returns The length of a dimension.
    [[nodiscard]] size_t lengthOf(int id) const
    {
        size_t length = 0;
        nc_inq_dimlen(m_file, id, &length);
        return length;
    }
    //! \returns The dimensions of a variable.
    [[nodiscard]] std::vector<int> dimensionsOf(int variable) const
    {
        int count = 0;
        nc_inq_varndims(m_file, variable, &count);
        std::vector<int> dimensions(static_cast<size_t>(count));
        nc_inq_vardimid(m_file, variable, dimensions.data());
        return dimensions;
    }

    //! \returns An attribute's text; empty when there is none.
    [[nodiscard]] std::string text(int variable, const char *attribute) const
    {
        nc_type type = 0;
        size_t length = 0;
        if (nc_inq_att(m_file, variable, attribute, &type, &length) !=
                NC_NOERR ||
            length == 0)
            return {};
        std::string result;
        if (type == NC_CHAR)
        {
            result.resize(length);
            nc_get_att_text(m_file, variable, attribute, result.data());
            result = result.c_str(); // Up to a closing zero.
        }
        else if (type == NC_STRING && length == 1)
        {
            char *given = nullptr;
            if (nc_get_att_string(m_file, variable, attribute, &given) ==
                    NC_NOERR &&
                given)
                result = given;
            nc_free_string(1, &given);
        }
        return trimmed(result);
    }

    //! \returns An attribute's numbers; empty when it has none.
    [[nodiscard]] std::vector<double> numbers(int variable,
                                              const char *attribute) const
    {
        nc_type type = 0;
        size_t length = 0;
        if (nc_inq_att(m_file, variable, attribute, &type, &length) !=
                NC_NOERR ||
            type == NC_CHAR || type == NC_STRING)
            return {};
        std::vector<double> values(length);
        nc_get_att_double(m_file, variable, attribute, values.data());
        return values;
    }

    /*!
     * \brief Reads a time coordinate as Julian days.
     * \param[in]  variable Its number.
     * \param[in]  unit     Such as "hours since 1970-01-01 00:00:00".
     * \param[out] times    Receives them.
     * \param[out] message  Why they were refused.
     * \returns false when the unit or the calendar cannot be used, or the
     *          times do not rise.
     */
    bool readTimes(int variable, const std::string &unit,
                   std::vector<double> &times, std::string &message) const
    {
        const std::string calendar = lowered(text(variable, "calendar"));
        const bool standard = calendar.empty() || calendar == "standard" ||
                              calendar == "gregorian";
        if (!standard && calendar != "proleptic_gregorian")
        {
            message = "the calendar \"" + calendar + "\" cannot be used";
            return false;
        }
        const size_t since = unit.find(" since ");
        static const std::map<std::string, double> perDay = {
            {"days", 1.0},        {"day", 1.0},       {"d", 1.0},
            {"hours", 24.0},      {"hour", 24.0},     {"hrs", 24.0},
            {"hr", 24.0},         {"h", 24.0},        {"minutes", 1440.0},
            {"minute", 1440.0},   {"min", 1440.0},    {"mins", 1440.0},
            {"seconds", kDay},    {"second", kDay},   {"secs", kDay},
            {"sec", kDay},        {"s", kDay}};
        const auto count =
            perDay.find(lowered(trimmed(unit.substr(0, since))));
        double epoch = 0.0;
        if (count == perDay.end() || !readEpoch(unit.substr(since + 7), epoch))
        {
            message = "the time unit \"" + unit + "\" cannot be read";
            return false;
        }
        // The standard calendar is the Julian one before 15 October 1582.
        if (standard && epoch < 2299160.5)
        {
            message = "the time unit \"" + unit +
                      "\" begins before the calendar of today";
            return false;
        }
        times.resize(lengthOf(dimensionsOf(variable).front()));
        if (!good(nc_get_var_double(m_file, variable, times.data()), message))
            return false;
        for (double &time : times)
            time = epoch + time / count->second;
        return timesRise(times, message);
    }

    /*!
     * \brief Reads what a time unit counts from.
     *
     * After the date and the time of day it may hold "UTC", "GMT" or an
     * offset from universal time, "+hh:mm", which is taken off.
     * \param[in]  given What stands after "since".
     * \param[out] epoch The Julian day.
     * \returns false when it cannot be read.
     */
    static bool readEpoch(const std::string &given, double &epoch)
    {
        std::string clean = trimmed(given);
        for (const char *zone : {"UTC", "GMT"})
            if (clean.size() > 3 && clean.ends_with(zone))
                clean = trimmed(clean.substr(0, clean.size() - 3));
        double ahead = 0.0;
        const size_t clock = clean.find(':');
        const size_t sign = clock == std::string::npos
                                ? std::string::npos
                                : clean.find_first_of("+-", clock);
        if (sign != std::string::npos)
        {
            int hours = 0, minutes = 0, used = 0;
            const std::string offset = clean.substr(sign + 1);
            if (std::sscanf(offset.c_str(), "%2d%n", &hours, &used) != 1)
                return false;
            std::string rest = offset.substr(static_cast<size_t>(used));
            if (!rest.empty() && rest[0] == ':')
                rest = rest.substr(1);
            double left = 0.0;
            if (!rest.empty() && !parseNumber(rest, left))
                return false;
            minutes = static_cast<int>(left);
            ahead = (clean[sign] == '-' ? -1.0 : 1.0) *
                    (hours / 24.0 + minutes / 1440.0);
            clean = trimmed(clean.substr(0, sign));
        }
        if (!parseDateTime(clean, epoch))
            return false;
        epoch -= ahead;
        return true;
    }

    /*!
     * \brief Adds a variable to the fields, or to what is left out.
     * \param[in]  variable Its number.
     * \param[in]  times    The time of every dimension that has one.
     * \param[out] message  Why reading it failed.
     * \returns false when the file could not be read.
     */
    bool take(
        int variable,
        const std::map<int, std::shared_ptr<const std::vector<double>>> &times,
        std::string &message)
    {
        const std::string name = nameOf(variable);
        const std::vector<int> dimensions = dimensionsOf(variable);
        nc_type type = 0;
        nc_inq_vartype(m_file, variable, &type);
        Packed packed;
        packed.variable = variable;
        packed.time = dimensions.size();
        int across = -1; // The dimension of the elements.
        size_t count = 1;
        bool several = false;
        for (size_t d = 0; d < dimensions.size(); ++d)
        {
            if (packed.time == dimensions.size() &&
                times.contains(dimensions[d]))
            {
                packed.time = d;
                packed.lengths.push_back(1);
                continue;
            }
            const size_t length = lengthOf(dimensions[d]);
            packed.lengths.push_back(length);
            several = several || (count > 1 && length > 1);
            if (across < 0 || length > count)
                across = dimensions[d];
            count = std::max(count, length);
        }
        if (packed.time == dimensions.size())
            return true; // It does not change in time.
        if (type == NC_CHAR || type > NC_UINT64 || several)
        {
            leftOut.emplace_back(
                name, several ? "it has more than one dimension beside time"
                              : "it holds no numbers");
            return true;
        }

        Field field;
        field.name = name;
        field.unit = text(variable, "units");
        field.times = times.at(dimensions[packed.time]);
        const std::string mesh = text(variable, "mesh");
        const std::string location = lowered(text(variable, "location"));
        static const std::map<std::string, HydroCouple::Spatial::MeshLocation>
            places = {{"node", HydroCouple::Spatial::MeshLocation::Node},
                      {"edge", HydroCouple::Spatial::MeshLocation::Edge},
                      {"face", HydroCouple::Spatial::MeshLocation::Face}};
        if (const auto place = places.find(location);
            !mesh.empty() && place != places.end())
        {
            field.mesh = mesh;
            field.location = place->second;
        }
        if (!elementNames(across, count, name, field.elements, message))
            return false;

        if (const auto scale = numbers(variable, "scale_factor");
            !scale.empty())
            packed.scale = scale.front();
        if (const auto offset = numbers(variable, "add_offset");
            !offset.empty())
            packed.offset = offset.front();
        packed.missing = numbers(variable, "missing_value");
        if (const auto fill = numbers(variable, "_FillValue"); !fill.empty())
            packed.missing.push_back(fill.front());
        else if (type == NC_DOUBLE || type == NC_FLOAT)
            packed.missing.push_back(type == NC_DOUBLE
                                         ? NC_FILL_DOUBLE
                                         : static_cast<double>(NC_FILL_FLOAT));
        else if (type == NC_SHORT || type == NC_INT)
            packed.missing.push_back(type == NC_SHORT ? NC_FILL_SHORT
                                                      : NC_FILL_INT);
        // A float file may give its missing value as a double.
        if (type == NC_FLOAT)
            for (double &none : packed.missing)
                none = static_cast<float>(none);
        fields.push_back(std::move(field));
        m_packed.push_back(std::move(packed));
        return true;
    }

    /*!
     * \brief Names the elements along a dimension.
     *
     * By the variable along it whose `cf_role` is `timeseries_id`, else by
     * its coordinate variable, else by their position, counted from 0. A
     * field without such a dimension has one element, named like the field.
     */
    bool elementNames(int along, size_t count, const std::string &field,
                      std::vector<std::string> &names, std::string &message)
    {
        names.clear();
        if (along < 0)
        {
            names.push_back(field);
            return true;
        }
        int variables = 0, chosen = -1;
        nc_inq_nvars(m_file, &variables);
        for (int variable = 0; variable < variables; ++variable)
        {
            const std::vector<int> dimensions = dimensionsOf(variable);
            if (dimensions.empty() || dimensions.front() != along)
                continue;
            const bool identifies =
                text(variable, "cf_role") == "timeseries_id";
            if (identifies || (chosen < 0 && dimensions.size() == 1 &&
                               nameOf(variable) == dimension(along)))
                chosen = variable;
            if (identifies)
                break;
        }
        for (size_t i = 0; i < count; ++i)
            names.push_back(std::to_string(i));
        if (chosen < 0)
            return true;
        nc_type type = 0;
        nc_inq_vartype(m_file, chosen, &type);
        const std::vector<int> dimensions = dimensionsOf(chosen);
        if (type == NC_STRING && dimensions.size() == 1)
        {
            std::vector<char *> given(count, nullptr);
            if (!good(nc_get_var_string(m_file, chosen, given.data()),
                      message))
                return false;
            for (size_t i = 0; i < count; ++i)
                names[i] = given[i] ? given[i] : "";
            nc_free_string(count, given.data());
        }
        else if (type == NC_CHAR && dimensions.size() == 2)
        {
            const size_t width = lengthOf(dimensions[1]);
            std::string all(count * width, '\0');
            if (!good(nc_get_var_text(m_file, chosen, all.data()), message))
                return false;
            for (size_t i = 0; i < count; ++i)
                names[i] = trimmed(all.substr(i * width, width).c_str());
        }
        else if (type != NC_CHAR && type != NC_STRING &&
                 dimensions.size() == 1)
        {
            std::vector<double> given(count);
            if (!good(nc_get_var_double(m_file, chosen, given.data()),
                      message))
                return false;
            for (size_t i = 0; i < count; ++i)
            {
                char number[32];
                std::snprintf(number, sizeof number, "%.15g", given[i]);
                names[i] = number;
            }
        }
        return true;
    }

    int m_file = -1;              //!< The library's number for it.
    std::vector<Packed> m_packed; //!< One per field.
};

} // namespace timeseriesprovider

#endif // TIMESERIESPROVIDER_NETCDFFILE_H
