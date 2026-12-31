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

#include <map>
#include <string>
#include <vector>

#include "always.h"
#include "drivers.h"
#include "log.h"
#include "meters.h"
#include "util.h"

using namespace std;

static map<uint32_t, const char *> builtins_mvt_lookup_;
static map<string, BuiltinDriver *> builtins_name_lookup_;
static bool builtins_prepared_ = false;

static void ensureBuiltinDriversPrepared()
{
    if (!builtins_prepared_)
    {
        prepareBuiltinDrivers();
    }
}

bool hasBuiltinDriver(string driver_name)
{
    ensureBuiltinDriversPrepared();
    return builtins_name_lookup_.count(driver_name) > 0;
}

bool loadBuiltinDriver(string driver_name)
{
    ensureBuiltinDriversPrepared();

    // Check that there is such a builtin driver.
    if (builtins_name_lookup_.count(driver_name) == 0) return false;

    if (lookupDriver(driver_name))
    {
        // A driver has already been loaded! Skip loading the builtin driver.
        return true;
    }

    BuiltinDriver *driver = builtins_name_lookup_[driver_name];
    if (driver->loaded) return true;

    string name = loadDriver("", driver->content);
    driver->loaded = true;

    return !name.empty();
}

const char *findBuiltinDriverWithMVT(uint16_t mfct, uchar ver, uchar type)
{
    ensureBuiltinDriversPrepared();
    uint16_t mfcts[] = { mfct, (uint16_t)(mfct & 0x7fff) };
    for (uint16_t m : mfcts)
    {
        uint32_t key = m << 16 | ver << 8 | type;
        auto i = builtins_mvt_lookup_.find(key);
        if (i != builtins_mvt_lookup_.end()) return i->second;
    }
    return NULL;
}

void findBuiltinDrivers(uint16_t mfct, uchar ver, uchar type, map<string, int> *ranks)
{
    ensureBuiltinDriversPrepared();
    uint16_t normalized_mfct = mfct & 0x7fff;
    uint16_t mfcts[] = { mfct, normalized_mfct };
    uchar versions[] = { ver, 0xff };
    uchar types[] = { type, 0xff };

    for (uint16_t m : mfcts)
    {
        for (uchar v : versions)
        {
            for (uchar t : types)
            {
                uint32_t key = m << 16 | v << 8 | t;
                auto i = builtins_mvt_lookup_.find(key);
                if (i == builtins_mvt_lookup_.end()) continue;
                int rank = (v != ver ? 1 : 0) + (t != type ? 1 : 0);
                auto r = ranks->find(i->second);
                if (r == ranks->end() || rank < r->second) (*ranks)[i->second] = rank;
            }
        }
    }
}

void removeBuiltinDriver(string name)
{
    ensureBuiltinDriversPrepared();
    builtins_name_lookup_.erase(name);
    debug("(drivers) removed builtin driver %s\n", name.c_str());

    for (size_t i = 0; i < wmbus_builtins_mvts_count; ++i)
    {
        uint32_t key = wmbus_builtins_mvts_ptr[i].mvt.mfct << 16 |
            wmbus_builtins_mvts_ptr[i].mvt.version << 8 |
            wmbus_builtins_mvts_ptr[i].mvt.type;
        if (name == wmbus_builtins_mvts_ptr[i].name)
        {
            builtins_mvt_lookup_.erase(key);
        }
    }
}

void prepareBuiltinDrivers()
{
    if (builtins_prepared_) return;
    builtins_prepared_ = true;

    for (size_t i = 0; i < wmbus_builtins_count; ++i)
    {
        builtins_name_lookup_[wmbus_builtins_ptr[i].name] = &wmbus_builtins_ptr[i];
        debug("(drivers) added builtin driver %s\n", wmbus_builtins_ptr[i].name);
        vector<string> aliases = splitString(wmbus_builtins_ptr[i].aliases, ',');
        for (string &a : aliases)
        {
            if (a.empty()) continue;
            builtins_name_lookup_[a] = &wmbus_builtins_ptr[i];
            debug("(drivers) added alias %s to driver %s\n", a.c_str(), wmbus_builtins_ptr[i].name);
        }
    }

    for (size_t i = 0; i < wmbus_builtins_mvts_count; ++i)
    {
        uint32_t key = wmbus_builtins_mvts_ptr[i].mvt.mfct << 16 |
            wmbus_builtins_mvts_ptr[i].mvt.version << 8 |
            wmbus_builtins_mvts_ptr[i].mvt.type;
        builtins_mvt_lookup_[key] = wmbus_builtins_mvts_ptr[i].name;
    }
}
