// Copyright (C) 2024-2026 Fredrik Öhrström (gpl-3.0-or-later)

#include "meters_common_implementation.h"

namespace {
struct Driver : public virtual MeterCommonImplementation {
  Driver(MeterInfo &mi, DriverInfo &di);
};

static bool ok = registerDriver([](DriverInfo &di) {
  di.setName("aquastream");
  di.setDefaultFields("name,id,total_m3,timestamp");
  di.setMeterType(MeterType::WaterMeter);
  di.addDetection(MANUFACTURER_IMT, 0x07, 0x01);
  di.addDetection(MANUFACTURER_SEN, 0x07, 0x84);
  di.setConstructor([](MeterInfo &mi, DriverInfo &di) {
    return std::shared_ptr<Meter>(new Driver(mi, di));
  });
});

Driver::Driver(MeterInfo &mi, DriverInfo &di)
    : MeterCommonImplementation(mi, di) {
  addOptionalLibraryFields("total_m3,meter_datetime,target_m3,target_date");

  addStringFieldWithExtractorAndLookup(
      "status",
      "Status and error flags.",
      DEFAULT_PRINT_PROPERTIES | PrintProperty::INCLUDE_TPL_STATUS,
      FieldMatcher::build()
          .set(MeasurementType::Instantaneous)
          .set(VIFRange::ErrorFlags),
      Translate::Lookup().add(
          Translate::Rule("ERROR_FLAGS", Translate::MapType::BitToString)
              .set(MaskBits(0xffff))
              .set(DefaultMessage("OK"))
              .add(Translate::Map(0x0001, "TAMPER", TestBit::Set))
              .add(Translate::Map(0x0004, "LOW_BATTERY", TestBit::Set))
              .add(Translate::Map(0x0008, "LEAK", TestBit::Set))
              .add(Translate::Map(0x0010, "TEMPORARY_ALARM", TestBit::Set))
              .add(Translate::Map(0x0020, "LEAKAGE", TestBit::Set))
              .add(Translate::Map(0x0030, "BURST", TestBit::Set))
              .add(Translate::Map(0x0080, "NO_FLOW", TestBit::Set))
              .add(Translate::Map(0x0100, "POWER_LOW", TestBit::Set))
              .add(Translate::Map(0x0200, "REVERSE", TestBit::Set))
              .add(Translate::Map(0x0400, "OVERFLOW", TestBit::Set))));

  addNumericFieldWithExtractor(
      "total_backwards",
      "The total water volume recorded backwards.",
      DEFAULT_PRINT_PROPERTIES,
      Quantity::Volume,
      VifScaling::Auto,
      DifSignedness::Signed,
      FieldMatcher::build()
          .set(MeasurementType::Instantaneous)
          .set(VIFRange::Volume)
          .set(TariffNr(1)));

  addNumericFieldWithExtractor(
      "flow",
      "The current water flow.",
      DEFAULT_PRINT_PROPERTIES,
      Quantity::Flow,
      VifScaling::Auto,
      DifSignedness::Signed,
      FieldMatcher::build()
          .set(MeasurementType::Instantaneous)
          .set(VIFRange::VolumeFlow));

  addNumericFieldWithExtractor(
      "flow_temperature",
      "Forward media temperature.",
      DEFAULT_PRINT_PROPERTIES,
      Quantity::Temperature,
      VifScaling::Auto,
      DifSignedness::Signed,
      FieldMatcher::build()
          .set(MeasurementType::Instantaneous)
          .set(VIFRange::FlowTemperature));

  addNumericFieldWithExtractor(
      "battery",
      "Remaining battery life in years.",
      DEFAULT_PRINT_PROPERTIES,
      Quantity::Time,
      VifScaling::None,
      DifSignedness::Signed,
      FieldMatcher::build()
          .set(MeasurementType::Instantaneous)
          .set(DifVifKey("02FD74")),
      Unit::Year,
      0.0027397260273972603);
}
} // namespace

// Test: AqWater aquastream 05933237 NOKEY
// telegram=|4644B42557920410050E7237329305B42501075B0030252F2F_04130342000084101300000000046D0D30F62B441349180000426CFF2A02FD17000002FD74DB152F2F2F2F2F2F2F|
// json={"_":"telegram","id": "05933237","media": "water","meter": "aquastream","meter_datetime": "2023-11-22 16:13","name": "AqWater","status": "OK","target_date": "2023-10-31","target_m3": 6.217,"timestamp": "1111-11-11T11:11:11Z","total_m3": 16.899,"total_backwards_m3": 0,"battery_y": 15.328767}
// fields=AqWater;05933237;16.899;1111-11-11 11:11.11

// Test: AqSen aquastream 12345678 NOKEY
// telegram=|5144AE4C7856341284078C209A7ACC0040252F2F_0413989606008410131C100000043B00000000025A6000046D0A29513C4413AA880600426C5E3B02FD17000002FD74E9132F2F2F2F2F2F2F2F2F2F2F2F2F|
// json={"_":"telegram","id": "12345678","media": "water","meter": "aquastream","meter_datetime": "2026-12-17 09:10","name": "AqSen","status": "OK","target_date": "2026-11-30","target_m3": 428.202,"timestamp": "1111-11-11T11:11:11Z","total_m3": 431.768,"total_backwards_m3": 4.124,"flow_m3h": 0,"flow_temperature_c": 9.6,"battery_y": 13.964384}
// fields=AqSen;12345678;431.768;1111-11-11 11:11.11

KEEP_DRIVER(aquastream);
