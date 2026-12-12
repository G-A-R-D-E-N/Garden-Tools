#include "object_base_fixture.hpp"

#include "fo4/plugin/field_access.hpp"

#include <string>

using namespace object_base_fixture;

namespace {

void expect_text_row(std::string_view signature, std::string_view subrecord, std::string_view label) {
  const auto path = std::string(signature) + "\\" + std::string(label);
  SCOPED_TRACE(path);
  const auto plugin = template_record_plugin(signature, 0x840, {{subrecord, zstr("Radicle text")}});
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000840:Patch.esp"));
  ASSERT_NE(record, nullptr);
  std::string text;
  ASSERT_EQ(fo4::read_record_field(plugin, *record, path, 0, text), fo4::FieldStatus::ok);
  EXPECT_EQ(text, "Radicle text");
}

}  // namespace

TEST(NameRows, EveryNamedRecordTypeReadsItsName) {
  for (const auto* signature :
       {"ACTI", "ALCH", "AMMO", "AVIF", "BOOK", "CELL", "CLAS", "CLFM", "CMPO", "CONT", "DOOR", "ENCH", "EXPL",
        "FACT", "FLOR", "FLST", "HAZD", "HDPT", "INGR", "KEYM", "KYWD", "LCTN", "LIGH", "MESG", "MGEF", "MISC",
        "MSTT", "NOTE", "OMOD", "PERK", "PROJ", "REFR", "SCOL", "SNCT", "SPEL", "STAT", "TACT", "TERM", "WRLD"}) {
    expect_text_row(signature, "FULL", "Name");
  }
}

TEST(NameRows, DescribedRecordTypesReadTheirDescription) {
  for (const auto* signature : {"ALCH", "AMMO", "ARMO", "AVIF", "CLAS", "COLL", "OMOD", "SPEL", "WEAP"}) {
    expect_text_row(signature, "DESC", "Description");
  }
}
