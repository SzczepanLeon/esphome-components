#pragma once
// Text value of a meter field, as used by the wmbus_meter text sensor.
// Kept free of ESPHome headers so that tests/host can check it as well.
// ::Meter is the wmbusmeters meter, not the wmbus_meter::Meter component.

#include <cmath>
#include <string>

#include "esphome/components/wmbus_common/meters.h"

namespace esphome {
namespace wmbus_meter {

// Text fields (status, version, ...) are returned as they are. Date and time
// fields (Quantity::PointInTime) are formatted like in the wmbusmeters JSON,
// so e.g. "target_datetime" gives "2026-08-31 23:59" and "at_date" gives
// "2020-12-31". Returns false if the field is unknown or has no value yet.
inline bool field_as_text(::Meter *meter, const std::string &field_name, std::string *out) {
  if (meter == nullptr)
    return false;

  FieldInfo *text = meter->findFieldInfo(field_name, Quantity::Text);
  if (text == nullptr)
    text = meter->findFieldInfo(field_name, Quantity::Flags);
  if (text != nullptr) {
    *out = meter->getStringValue(text);
    return true;
  }

  std::string name;
  Unit unit;
  if (!extractUnit(field_name, &name, &unit))
    return false;
  if (unit != Unit::DateLT && unit != Unit::DateTimeLT && unit != Unit::DateTimeUTC)
    return false;
  if (meter->findFieldInfo(name, Quantity::PointInTime) == nullptr)
    return false;

  double v = meter->getNumericValue(name, unit);
  if (std::isnan(v))
    return false;

  if (unit == Unit::DateLT)
    *out = strdate(v);
  else if (unit == Unit::DateTimeLT)
    *out = strdatetime(v);
  else
    *out = strTimestampUTC(v);
  return true;
}

}  // namespace wmbus_meter
}  // namespace esphome
