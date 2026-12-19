#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <rfl/DocCatalog.hpp>
#include <rfl/Result.hpp>
#include <rfl/Size.hpp>
#include <rfl/Validator.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/enums.hpp>
#include <rfl/internal/DirectFieldNames.hpp>
#include <rfl/internal/PackedFieldNames.hpp>
#include <rfl/introspect.hpp>
#include <rfl/to_view.hpp>
#include <string>
#include <string_view>

#define RFL_HDR_CHECK(cond)                                            \
  do {                                                                 \
    if (!(cond)) {                                                     \
      std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__,    \
                   __LINE__, #cond);                                   \
      std::abort();                                                    \
    }                                                                  \
  } while (false)

namespace {

enum class HeaderOnlyMode { Live, Replay, Studio };

struct HeaderOnlyDto {
  int id;
  std::string label;
  double score;
};

rfl::Result<int> make_result(const bool _ok) {
  if (_ok) return 42;
  return rfl::error("header-only failure");
}

struct HdrMeta {
  std::string_view description{};
  std::string_view category{};
};

struct HdrDefaults {
  std::string_view category;
  constexpr HdrMeta operator()(HdrMeta _m) const noexcept {
    if (_m.category.empty()) _m.category = category;
    return _m;
  }
};

struct HdrProc {
  using Payload = HeaderOnlyDto;
  using Success = rfl::Nothing;
};

struct HdrSection {
  static constexpr auto d = rfl::doc_builder<HdrMeta>(HdrDefaults{"core"});
  static constexpr auto entries = rfl::doc_section(
      d.proc<HdrProc>(
          {.description = "Header-only proc"},
          rfl::req_fields({
              {rfl::field_key<&HeaderOnlyDto::id>(), "Identifier"},
              {"label", "Human label"},
          })));
};

struct HdrCatalog : rfl::DocCatalog<HdrSection> {};

}  // namespace

int main() {
  // 1. Enum reflection (explicit reflectcpp::headers use case).
  const auto ok_enum = rfl::string_to_enum<HeaderOnlyMode>("Replay");
  RFL_HDR_CHECK(ok_enum.has_value() && *ok_enum == HeaderOnlyMode::Replay);
  RFL_HDR_CHECK(rfl::enum_to_string(HeaderOnlyMode::Studio) == "Studio");
  const auto bad_enum = rfl::string_to_enum<HeaderOnlyMode>("Unknown");
  RFL_HDR_CHECK(!bad_enum.has_value() && !bad_enum.error().what().empty());

  // 2. Result & Error (eager, copy, move, details, lazy missing/packed/keys).
  const auto ok_res = make_result(true);
  RFL_HDR_CHECK(ok_res.has_value() && *ok_res == 42);
  const auto err_res = make_result(false);
  RFL_HDR_CHECK(!err_res.has_value() &&
                err_res.error().what() == "header-only failure");
  const auto err_copy = err_res.error();
  RFL_HDR_CHECK(err_copy.what() == "header-only failure");
  RFL_HDR_CHECK(err_copy.details().size() == 1U);

  using Names =
      rfl::internal::DirectFieldNames<HeaderOnlyDto,
                                      rfl::internal::DirectCasePipeline<>>;
  const auto& packed = rfl::internal::DirectPackedFieldNames<Names>::kData;
  for (std::size_t i = 0U; i < Names::names_.size(); ++i) {
    RFL_HDR_CHECK(packed.at(i) == Names::names_[i]);
    RFL_HDR_CHECK(rfl::internal::packed_field_name(packed.raw(), i) ==
                  Names::names_[i]);
  }
  const auto lazy_packed = rfl::Error::make_lazy_missing_fields_packed(
      packed.raw(), Names::names_.size(),
      (std::uint64_t{1} << 0) | (std::uint64_t{1} << 2));
  RFL_HDR_CHECK(lazy_packed.what().find("Field named 'id' not found.") !=
                std::string::npos);
  RFL_HDR_CHECK(lazy_packed.what().find("Field named 'score' not found.") !=
                std::string::npos);
  RFL_HDR_CHECK(lazy_packed.details().size() == 2U);

  const auto lazy_long = rfl::Error::make_lazy_unused_field(
      "a_header_only_unused_key_exceeding_twenty_four_bytes");
  RFL_HDR_CHECK(lazy_long.what().find("a_header_only_unused_key") !=
                std::string::npos);
  RFL_HDR_CHECK(lazy_long.details().size() == 1U);

  // 3. Validators (comparisons + Size) without linking libreflectcpp.a.
  using NonEmpty = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;
  RFL_HDR_CHECK(NonEmpty::from_value("ok").has_value());
  const auto bad_sz = NonEmpty::from_value("");
  RFL_HDR_CHECK(!bad_sz.has_value() &&
                bad_sz.error().what().find("Size validation failed:") !=
                    std::string::npos);

  using PosI64 = rfl::Validator<std::int64_t, rfl::Minimum<1>>;
  const auto bad_i = PosI64::from_value(-3);
  RFL_HDR_CHECK(!bad_i.has_value() &&
                bad_i.error().what().find("-3") != std::string::npos);

  using SmallU64 = rfl::Validator<std::uint64_t, rfl::Maximum<10U>>;
  const auto bad_u = SmallU64::from_value(25U);
  RFL_HDR_CHECK(!bad_u.has_value() &&
                bad_u.error().what().find("25") != std::string::npos);

  using BoundedF64 = rfl::Validator<double, rfl::Minimum<1.5>>;
  const auto bad_d = BoundedF64::from_value(0.25);
  RFL_HDR_CHECK(!bad_d.has_value() &&
                bad_d.error().what().find("0.25") != std::string::npos);

  // 4. Core struct reflection view.
  HeaderOnlyDto dto{7, "hello", 2.5};
  const auto view = rfl::to_view(dto);
  RFL_HDR_CHECK(*view.get<"id">() == 7);
  RFL_HDR_CHECK(*view.get<"label">() == "hello");

  // 5. Standalone wire-type introspection without optional codec headers.
  static_assert(rfl::is_reflected_struct_v<HeaderOnlyDto>);
  static_assert(rfl::wire_type_kind_v<HeaderOnlyMode> ==
                rfl::WireTypeKind::Enum);
  static_assert(rfl::WireTypeInfo<std::vector<std::string>>::element_kind ==
                rfl::WireTypeKind::String);
  static_assert(rfl::WireTypeInfo<rfl::Generic>::is_any);
  static_assert(rfl::WireTypeInfo<rfl::json::Raw>::is_raw_json);
  int introspect_count = 0;
  rfl::for_each_field<HeaderOnlyDto>([&](const rfl::FieldInfo& _info) {
    if (_info.name == "id") {
      RFL_HDR_CHECK(_info.wire_type.kind == rfl::WireTypeKind::Integer);
    } else if (_info.name == "label") {
      RFL_HDR_CHECK(_info.wire_type.kind == rfl::WireTypeKind::String);
    } else if (_info.name == "score") {
      RFL_HDR_CHECK(_info.wire_type.kind == rfl::WireTypeKind::Floating);
    }
    ++introspect_count;
  });
  RFL_HDR_CHECK(introspect_count == 3);

  // 6. Standalone header-only DocCatalog with checked field keys.
  static_assert(HdrCatalog::validate_unique_keys());
  static_assert(HdrCatalog::proc_meta<HdrProc>().category == "core");
  static_assert(
      rfl::constexpr_field_doc<HeaderOnlyDto, rfl::CatalogDocs<HdrCatalog>>(
          0, "id")
          ->description == "Identifier");
  return 0;
}
