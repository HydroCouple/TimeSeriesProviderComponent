// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Caleb Buahin

/*!
 * \file   source.h
 * \brief  What a file of time series offers, and the readers for tables.
 */

#ifndef TIMESERIESPROVIDER_SOURCE_H
#define TIMESERIESPROVIDER_SOURCE_H

#include "text.h"

#include "hydrocouplesdk/io/uriresolver.h"
#include "hydrocouplespatial.h"

#include <filesystem>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace timeseriesprovider {

/*!
 * \brief One quantity of a file that changes in time, with one value per
 *        element at each of its times.
 */
struct Field
{
    std::string name;                  //!< Its name in the file.
    std::string unit;                  //!< As the file spells it; empty when it gives none.
    std::vector<std::string> elements; //!< Their names, one or more.
    std::shared_ptr<const std::vector<double>> times; //!< Julian days, rising.
    std::string mesh; //!< The UGRID mesh it is on; empty when on none.
    //! What its elements are on `mesh`.
    HydroCouple::Spatial::MeshLocation location =
        HydroCouple::Spatial::MeshLocation::Face;
};

/*!
 * \brief A file of time series that has been opened.
 */
class Source
{
  public:
    virtual ~Source() = default;

    /*!
     * \brief Reads the values of a field at one of its times.
     * \param[in]  field   Position in `fields`.
     * \param[in]  time    Position in the field's `times`.
     * \param[out] values  Receives one per element; NaN where missing.
     * \param[out] message Why it failed.
     * \returns false when the file could not be read.
     */
    [[nodiscard]] virtual bool row(size_t field, size_t time,
                                   std::vector<double> &values,
                                   std::string &message) = 0;

    std::string path;          //!< As given.
    std::vector<Field> fields; //!< All that can be used.
    //! What changes in time and cannot be used, each with the reason.
    std::vector<std::pair<std::string, std::string>> leftOut;

    //! \returns The file's name without its folder.
    [[nodiscard]] std::string file() const
    {
        return std::filesystem::path(path).filename().string();
    }
    //! \returns The file's name without its folder and its ending.
    [[nodiscard]] std::string stem() const
    {
        return std::filesystem::path(path).stem().string();
    }
};

/*!
 * \brief Checks that times rise and none is missing.
 * \param[in]  times   Julian days.
 * \param[out] message Names the first time at fault.
 * \returns false when one is not later than the one before it.
 */
inline bool timesRise(const std::vector<double> &times, std::string &message)
{
    for (size_t i = 0; i < times.size(); ++i)
        if (!std::isfinite(times[i]) || (i > 0 && !(times[i] > times[i - 1])))
        {
            message = "its times must rise, and number " +
                      std::to_string(i + 1) +
                      (std::isfinite(times[i])
                           ? ", " + dateTimeText(times[i]) + ", does not"
                           : " is missing");
            return false;
        }
    message = times.empty() ? "it holds no times" : "";
    return !times.empty();
}

/*!
 * \brief A table in a text file: one line per time, one column per series.
 *
 * | Format | Lines |
 * | --- | --- |
 * | `csv` | Fields set apart by commas, or by tabs where the line has no comma; a field may stand in double quotes. The first field is the time. A first line whose first field is not a time names the columns. A last column without a name and without values, from a comma at the end of every line, is dropped. Lines that begin with `#` or `;` are skipped |
 * | `w2` | CE-QUAL-W2 input in columns of 8 characters: two lines of title, one with the names, then the day number and the values |
 * | `swmm` | SWMM time series: date, time and value, set apart by spaces. Where the date is left out, that of the line before holds. Comments begin with `;` |
 */
class Table : public Source
{
  public:
    /*!
     * \brief Reads a whole table.
     * \param[in]  reference The path, or an address that the host can read.
     * \param[in]  format    `csv`, `w2` or `swmm`.
     * \param[in]  elements  Whether the columns are the elements of one
     *                       field, which is then named after the file,
     *                       instead of a field each.
     * \param[in]  dayOne    The Julian day that the day number 1 stands for;
     *                       NaN when not given.
     * \param[out] message   Why the file was refused, with the line.
     * \returns false when it was refused.
     */
    [[nodiscard]] bool open(const std::string &reference,
                            const std::string &format, bool elements,
                            double dayOne, std::string &message)
    {
        path = reference;
        m_dayOne = dayOne;
        std::string text;
        if (!HydroCouple::SDK::IO::readReference(reference, text, message))
            return false;
        std::stringstream lines(text);
        std::string line;
        size_t number = 0;
        while (std::getline(lines, line))
        {
            ++number;
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            const bool read = format == "w2"     ? w2(line, number, message)
                              : format == "swmm" ? swmm(line, message)
                                                 : csv(line, message);
            if (!read)
            {
                message = file() + ", line " + std::to_string(number) + ": " +
                          message;
                return false;
            }
        }
        if (!timesRise(m_times, message))
        {
            message = file() + ": " + message;
            return false;
        }
        if (m_names.size() != m_columns)
        {
            m_names.clear();
            for (size_t c = 0; c < m_columns; ++c)
                m_names.push_back(
                    m_columns == 1 ? stem()
                                   : stem() + "_" + std::to_string(c + 1));
        }
        // A comma at the end of every line makes a last column of nothing.
        const size_t width = m_columns;
        if (m_columns > 1 && m_names.back().empty() && nothingIn(width - 1))
        {
            --m_columns;
            m_names.pop_back();
            for (size_t i = 0; i < m_values.size() / width; ++i)
                std::copy_n(m_values.begin() +
                                static_cast<std::ptrdiff_t>(i * width),
                            m_columns,
                            m_values.begin() +
                                static_cast<std::ptrdiff_t>(i * m_columns));
        }
        for (size_t c = 0; c < m_columns; ++c)
            if (m_names[c].empty())
            {
                message = file() + ": the column of values " +
                          std::to_string(c + 1) + " has no name";
                return false;
            }
        auto times = std::make_shared<const std::vector<double>>(
            std::move(m_times));
        m_whole = elements;
        if (elements)
            fields.push_back({stem(), "", m_names, times, "", {}});
        else
            for (const std::string &name : m_names)
                fields.push_back({name, "", {name}, times, "", {}});
        return true;
    }

    [[nodiscard]] bool row(size_t field, size_t time,
                           std::vector<double> &values,
                           std::string &) override
    {
        const auto first = m_values.begin() +
                           static_cast<std::ptrdiff_t>(time * m_columns);
        if (m_whole)
            values.assign(first,
                          first + static_cast<std::ptrdiff_t>(m_columns));
        else
            values.assign(1, first[static_cast<std::ptrdiff_t>(field)]);
        return true;
    }

  private:
    //! Takes calendar text, a Julian day, or a day number with `dayOne`.
    bool time(const std::string &text, double &julianDay,
              std::string &message) const
    {
        if (parseDateTime(text, julianDay))
            return true;
        if (!parseNumber(text, julianDay))
        {
            message = "\"" + trimmed(text) + "\" is not a time";
            return false;
        }
        if (!std::isnan(m_dayOne))
            julianDay += m_dayOne - 1.0;
        // Julian days of the years 1000 to 9999.
        if (julianDay < 2086307.5 || julianDay > 5373484.5)
        {
            message = "the time " + trimmed(text) +
                      " is a day number; give day_one, the date of day 1";
            return false;
        }
        return true;
    }

    //! \returns Whether a column has no value in any line.
    [[nodiscard]] bool nothingIn(size_t column) const
    {
        for (size_t i = column; i < m_values.size(); i += m_columns)
            if (!std::isnan(m_values[i]))
                return false;
        return true;
    }

    //! Adds a line: the time and the texts of its values.
    bool add(double julianDay, const std::vector<std::string> &texts,
             std::string &message)
    {
        if (m_times.empty())
        {
            m_columns = texts.size();
            if (!m_names.empty() && m_names.size() != m_columns)
            {
                message = "it has " + std::to_string(m_columns) +
                          " values under " + std::to_string(m_names.size()) +
                          " names";
                return false;
            }
        }
        if (texts.size() != m_columns || texts.empty())
        {
            message = "it has " + std::to_string(texts.size()) +
                      " values where the first line has " +
                      std::to_string(m_columns);
            return false;
        }
        m_times.push_back(julianDay);
        for (const std::string &text : texts)
        {
            double value = 0.0;
            if (!parseValue(text, value))
            {
                message = "\"" + trimmed(text) + "\" is not a number";
                return false;
            }
            m_values.push_back(value);
        }
        return true;
    }

    bool csv(const std::string &line, std::string &message)
    {
        const std::string clean = trimmed(line);
        if (clean.empty() || clean[0] == '#' || clean[0] == ';')
            return true;
        const char between = line.find(',') != std::string::npos ? ',' : '\t';
        std::vector<std::string> parts(1);
        bool quoted = false;
        for (const char c : line)
        {
            if (c == '"')
                quoted = !quoted;
            else if (c == between && !quoted)
                parts.emplace_back();
            else
                parts.back().push_back(c);
        }
        for (std::string &part : parts)
            part = trimmed(part);
        const std::string first = parts.front();
        parts.erase(parts.begin());
        double julianDay = 0.0;
        if (!time(first, julianDay, message))
        {
            double number = 0.0;
            // The first line may name the columns.
            if (m_times.empty() && m_names.empty() && !parts.empty() &&
                !parseNumber(first, number))
            {
                m_names = parts;
                return true;
            }
            return false;
        }
        return add(julianDay, parts, message);
    }

    bool w2(const std::string &line, size_t number, std::string &message)
    {
        if (number == 3)
        {
            std::stringstream words(line);
            std::string word;
            words >> word; // The name of the day number.
            while (words >> word)
                m_names.push_back(word);
        }
        if (number <= 3 || trimmed(line).empty())
            return true;
        std::vector<std::string> parts;
        for (size_t at = 0; at < line.size(); at += 8)
            parts.push_back(trimmed(line.substr(at, 8)));
        while (parts.back().empty())
            parts.pop_back();
        // Names that do not fit the columns are not theirs.
        if (m_times.empty() && m_names.size() != parts.size() - 1)
            m_names.clear();
        double julianDay = 0.0;
        if (!time(parts.front(), julianDay, message))
            return false;
        parts.erase(parts.begin());
        return add(julianDay, parts, message);
    }

    bool swmm(const std::string &line, std::string &message)
    {
        std::stringstream words(line.substr(0, line.find(';')));
        std::vector<std::string> parts;
        std::string word;
        while (words >> word)
            parts.push_back(word);
        if (parts.empty())
            return true;
        if (parts.size() == 3)
        {
            m_date = parts.front();
            parts.erase(parts.begin());
        }
        if (parts.size() != 2 || m_date.empty())
        {
            message = "it must hold a date, a time and a value";
            return false;
        }
        double julianDay = 0.0, hours = 0.0;
        // SWMM also takes the time of day as hours with decimals.
        const bool decimal = parseNumber(parts[0], hours);
        if (!parseDateTime(decimal ? m_date : m_date + " " + parts[0],
                           julianDay))
        {
            message =
                "\"" + m_date + " " + parts[0] + "\" is not a date and time";
            return false;
        }
        return add(julianDay + hours / 24.0, {parts[1]}, message);
    }

    double m_dayOne = kNaN;           //!< Julian day of the day number 1.
    size_t m_columns = 0;             //!< Of values.
    bool m_whole = false;             //!< All columns are one field.
    std::vector<std::string> m_names; //!< Of the columns.
    std::vector<double> m_times;      //!< Until open() hands them on.
    std::vector<double> m_values;     //!< Line after line.
    std::string m_date;               //!< Of the SWMM line before.
};

} // namespace timeseriesprovider

#endif // TIMESERIESPROVIDER_SOURCE_H
