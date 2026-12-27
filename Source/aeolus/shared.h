// ----------------------------------------------------------------------------
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation; either version 3 of the License, or
//  (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program.  If not, see <http://www.gnu.org/licenses/>.
//
// ----------------------------------------------------------------------------

#pragma once

#include "aeolus/globals.h"

#include <atomic>

AEOLUS_NAMESPACE_BEGIN

/**
 * @brief A value that the audio thread and the main thread both read and change.
 * Unlike std::atomic it can be copied, and so be kept in a vector.
 */
template <typename T>
class Shared
{
public:
    Shared(T v = T{}) noexcept : _value{v} {}
    Shared(const Shared& other) noexcept : _value{other._value.load()} {}

    Shared& operator =(const Shared& other) noexcept { _value = other._value.load(); return *this; }
    Shared& operator =(T v) noexcept { _value = v; return *this; }

    operator T() const noexcept { return _value.load(); }

private:
    std::atomic<T> _value;
};

AEOLUS_NAMESPACE_END
