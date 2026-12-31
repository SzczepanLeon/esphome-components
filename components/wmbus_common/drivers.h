/*
 Copyright (C) 2024 Fredrik Öhrström (gpl-3.0-or-later)

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef DRIVERS_H_
#define DRIVERS_H_

#include "always.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>

struct BuiltinDriver
{
    const char *name;
    const char *aliases;
    const char *content;
    bool loaded;
};

struct MVT
{
    uint16_t mfct;
    uchar version;
    uchar type;
};

struct MapToDriver {
    MVT mvt;
    const char *name;
};

// Provided either by generated_database.cpp (host builds) or by ESPHome codegen
// (containing only the drivers selected in the YAML configuration).
extern BuiltinDriver *wmbus_builtins_ptr;
extern size_t wmbus_builtins_count;
extern const MapToDriver *wmbus_builtins_mvts_ptr;
extern size_t wmbus_builtins_mvts_count;

void prepareBuiltinDrivers();
bool loadBuiltinDriver(std::string driver_name);
// True if there is a builtin driver (loaded or not) with this name.
bool hasBuiltinDriver(std::string driver_name);
// The builtin driver that has exactly this mvt (a wildcard only equals a wildcard), or NULL.
const char *findBuiltinDriverWithMVT(uint16_t mfct, uchar ver, uchar type);
// Add the builtin drivers that detect this mvt to ranks, with the number of wildcards (0-2) of
// their matching mvt, unless the driver is already there with a better (lower) rank.
void findBuiltinDrivers(uint16_t mfct, uchar ver, uchar type, std::map<std::string,int> *ranks);
void removeBuiltinDriver(std::string driver_name);

#endif
