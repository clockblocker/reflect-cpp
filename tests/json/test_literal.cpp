#include <cassert>
#include <compare>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "write_and_read.hpp"

namespace test_literal {

using FirstName = rfl::Literal<"Homer", "Marge", "Bart", "Lisa", "Maggie">;
using LastName = rfl::Literal<"Simpson">;

struct Person {
  rfl::Rename<"firstName", FirstName> first_name;
  rfl::Rename<"lastName", LastName> last_name;
  std::vector<Person> children;
};

TEST(json, test_literal) {
  static_assert(!FirstName::template contains_any<LastName>(),
                "Must be false.");
  static_assert(FirstName::template contains_any<FirstName>(), "Must be true.");
  static_assert(FirstName::template contains_all<FirstName>(), "Must be true.");

  const auto bart = Person{.first_name = FirstName::make<"Bart">()};

  write_and_read(bart,
                 R"({"firstName":"Bart","lastName":"Simpson","children":[]})");
}

TEST(json, test_literal_reports_unsupported_string) {
  const auto res = rfl::json::read<Person>(
      R"({"firstName":"Ned","lastName":"Simpson","children":[]})");
  ASSERT_FALSE(res);
  EXPECT_EQ(res.error().what(),
            "Failed to parse field 'firstName': Literal does not support "
            "string 'Ned'. The following strings are supported: 'Homer', "
            "'Marge', 'Bart', 'Lisa', 'Maggie'.");
}

TEST(json, test_literal_has_duplicates) {
  static_assert(!FirstName::has_duplicates());
  static_assert(!LastName::has_duplicates());
  static_assert(rfl::Literal<"a", "a">::has_duplicates());
  static_assert(rfl::Literal<"a", "b", "c", "a">::has_duplicates());
  static_assert(rfl::Literal<"z", "m", "a", "m", "b">::has_duplicates());

  using UniqueLarge = rfl::Literal<
      "f15", "f03", "f28", "f00", "f19", "f07", "f24", "f11", "f31", "f02",
      "f16", "f21", "f08", "f26", "f13", "f05", "f29", "f01", "f18", "f10",
      "f25", "f06", "f22", "f14", "f30", "f04", "f17", "f20", "f09", "f27",
      "f12", "f23">;
  using DuplicateLarge = rfl::Literal<
      "f15", "f03", "f28", "f00", "f19", "f07", "f24", "f11", "f31", "f02",
      "f16", "f21", "f08", "f26", "f13", "f05", "f29", "f01", "f18", "f10",
      "f25", "f06", "f22", "f14", "f30", "f04", "f17", "f20", "f09", "f27",
      "f12", "f19">;
  static_assert(!UniqueLarge::has_duplicates());
  static_assert(DuplicateLarge::has_duplicates());

  static_assert(rfl::internal::no_duplicate_field_names<rfl::Tuple<>>());
  static_assert(rfl::internal::no_duplicate_field_names<
                rfl::Tuple<rfl::Field<"a", int>>>());
  static_assert(
      rfl::internal::no_duplicate_field_names<
          rfl::Tuple<rfl::Field<"b", int>, rfl::Field<"a", int>,
                     rfl::Field<"c", int>>>());
  static_assert(
      !rfl::internal::no_duplicate_field_names<
          rfl::Tuple<rfl::Field<"b", int>, rfl::Field<"a", int>,
                     rfl::Field<"b", double>>>());
  SUCCEED();
}

TEST(json, test_literal_boundaries_and_wide_lookup) {
  // Boundary N=8 (linear scan) and N=9 (sorted binary search).
  using Lit8 = rfl::Literal<"k7", "k2", "k5", "k0", "k4", "k1", "k6", "k3">;
  using Lit9 =
      rfl::Literal<"k7", "k2", "k5", "k0", "k4", "k1", "k6", "k3", "k8">;
  using LitEmptyEntry = rfl::Literal<"", "a", "ab", "abc", "b", "c", "d", "e",
                                     "f", "long_identifier_exceeding_sso_buf">;

  static_assert(Lit8::size() == 8);
  static_assert(Lit9::size() == 9);
  static_assert(Lit8::contains<"k0">());
  static_assert(!Lit8::contains<"k8">());
  static_assert(Lit9::contains<"k8">());
  static_assert(!Lit9::contains<"k9">());
  static_assert(Lit9::value_of<"k8">() == 8);
  static_assert(Lit9::value_of<"k7">() == 0);
  static_assert(LitEmptyEntry::contains<"">());
  static_assert(LitEmptyEntry::value_of<"">() == 0);
  static_assert(LitEmptyEntry::name_of<0>().name_view().empty());
  static_assert(
      LitEmptyEntry::name_of<9>().name_view() ==
      "long_identifier_exceeding_sso_buf");
  static_assert(
      LitEmptyEntry::name_of<9>()
          .name_view()
          .data()[LitEmptyEntry::name_of<9>().name_view().size()] == '\0');

  const auto names8 = Lit8::names();
  ASSERT_EQ(names8.size(), 8U);
  for (std::size_t i = 0; i < names8.size(); ++i) {
    EXPECT_TRUE(Lit8::contains(names8[i]));
    const auto res = Lit8::from_string(names8[i]);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().value(), i);
    EXPECT_EQ(res.value().str(), names8[i]);
    EXPECT_EQ(res.value().name(), names8[i]);
  }
  EXPECT_FALSE(Lit8::contains("k8"));
  EXPECT_FALSE(Lit8::from_string("k8").has_value());

  const auto names9 = Lit9::strings();
  ASSERT_EQ(names9.size(), 9U);
  for (std::size_t i = 0; i < names9.size(); ++i) {
    EXPECT_TRUE(Lit9::contains(std::string_view(names9[i])));
    const auto res = Lit9::from_string(std::string_view(names9[i]));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().value(), i);
    EXPECT_EQ(res.value().str(), names9[i]);
  }
  EXPECT_FALSE(Lit9::contains("k9"));
  EXPECT_FALSE(Lit9::contains("k"));
  EXPECT_FALSE(Lit9::contains("k88"));

  // Empty string as a valid literal entry in a wide (> 8) Literal.
  EXPECT_TRUE(LitEmptyEntry::contains(""));
  const auto empty_res = LitEmptyEntry::from_string("");
  ASSERT_TRUE(empty_res.has_value()) << empty_res.error().what();
  EXPECT_EQ(empty_res.value().value(), 0);
  EXPECT_EQ(empty_res.value().str(), "");

  // Wide unsorted 64-entry Literal with varied lengths and common prefixes.
  using Wide64 = rfl::Literal<
      "status_pending_validation_01", "status_queued_02",
      "status_running_task_03", "status_retrying_backoff_04",
      "status_completed_ok_05", "status_failed_timeout_06",
      "status_cancelled_user_07", "status_paused_manual_08",
      "event_user_created_09", "event_user_updated_profile_10",
      "event_user_deleted_11", "event_session_started_12",
      "event_session_refreshed_13", "event_session_expired_14",
      "event_order_placed_15", "event_order_confirmed_16",
      "event_order_shipped_17", "event_order_delivered_18",
      "event_order_refunded_19", "event_payment_authorized_20",
      "event_payment_captured_21", "event_payment_declined_22",
      "event_invoice_generated_23", "event_invoice_paid_24",
      "metric_cpu_utilization_25", "metric_memory_rss_bytes_26",
      "metric_disk_iops_read_27", "metric_disk_iops_write_28",
      "metric_net_rx_packets_29", "metric_net_tx_packets_30",
      "metric_http_requests_total_31", "metric_http_latency_p99_32",
      "error_invalid_argument_33", "error_permission_denied_34",
      "error_resource_exhausted_35", "error_deadline_exceeded_36",
      "error_not_found_entity_37", "error_already_exists_38",
      "error_failed_precondition_39", "error_aborted_conflict_40",
      "error_out_of_range_index_41", "error_unimplemented_op_42",
      "error_internal_unexpected_43", "error_unavailable_service_44",
      "error_data_loss_corrupt_45", "error_unauthenticated_46",
      "config_log_level_debug_47", "config_log_level_info_48",
      "config_log_level_warn_49", "config_log_level_error_50",
      "config_max_connections_51", "config_idle_timeout_ms_52",
      "config_retry_max_count_53", "config_tls_min_version_54",
      "config_compression_zstd_55", "config_compression_gzip_56",
      "config_cache_eviction_lru_57", "config_cache_eviction_lfu_58",
      "config_queue_mode_fifo_59", "config_queue_mode_lifo_60",
      "config_auth_provider_oidc_61", "config_auth_provider_saml_62",
      "config_region_us_east_1_63", "config_region_eu_central_1_64">;

  static_assert(Wide64::size() == 64);
  static_assert(!Wide64::has_duplicates());
  static_assert(Wide64::value_of<"status_pending_validation_01">() == 0);
  static_assert(Wide64::value_of<"config_region_eu_central_1_64">() == 63);
  static_assert(Wide64::contains<"metric_http_latency_p99_32">());
  static_assert(!Wide64::contains<"metric_http_latency_p99_3">());

  const auto all_names = Wide64::names();
  ASSERT_EQ(all_names.size(), 64U);
  for (std::size_t i = 0; i < all_names.size(); ++i) {
    EXPECT_TRUE(Wide64::contains(all_names[i]));
    const auto parsed = Wide64::from_string(all_names[i]);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(parsed.value().value(), i);
    EXPECT_EQ(parsed.value().str(), all_names[i]);
    EXPECT_EQ(parsed.value().reflection(), all_names[i]);
    EXPECT_EQ(parsed.value(), all_names[i]);
    EXPECT_EQ(parsed.value(), std::string_view(all_names[i]));
    EXPECT_EQ(parsed.value(), all_names[i].c_str());

    const auto by_val =
        Wide64::from_value(static_cast<Wide64::ValueType>(i));
    ASSERT_TRUE(by_val.has_value()) << by_val.error().what();
    EXPECT_EQ(by_val.value(), parsed.value());
  }

  // Exact misses, prefix/suffix near-misses, and out-of-range value.
  EXPECT_FALSE(Wide64::contains(""));
  EXPECT_FALSE(Wide64::contains("status_queued_0"));
  EXPECT_FALSE(Wide64::contains("status_queued_02_extra"));
  EXPECT_FALSE(Wide64::contains("config_region_eu_central_1_65"));
  EXPECT_FALSE(Wide64::contains("a"));
  EXPECT_FALSE(Wide64::contains("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"));
  EXPECT_FALSE(Wide64::from_string("status_queued_0").has_value());
  EXPECT_FALSE(Wide64::from_value(64).has_value());
}

TEST(json, test_literal_duplicates_preserve_first_match) {
  // Small (<= 8) Literal with duplicates.
  using SmallDup = rfl::Literal<"a", "b", "a">;
  static_assert(SmallDup::has_duplicates());
  static_assert(SmallDup::value_of<"a">() == 0);
  static_assert(SmallDup::value_of<"b">() == 1);
  static_assert(SmallDup::make<"a">().value() == 0);

  const auto small_a = SmallDup::from_string("a");
  ASSERT_TRUE(small_a.has_value()) << small_a.error().what();
  EXPECT_EQ(small_a.value().value(), 0);
  EXPECT_EQ(small_a.value().str(), "a");

  // Same-type comparison compares index; different-type compares name.
  const auto dup0 = SmallDup::from_value<0>();
  const auto dup2 = SmallDup::from_value<2>();
  EXPECT_NE(dup0, dup2);
  EXPECT_LT(dup0, dup2);
  EXPECT_EQ(dup2.str(), "a");
  EXPECT_EQ(dup2, rfl::Literal<"a">::make<"a">());
  EXPECT_EQ(dup2, "a");

  // Wide (> 8) Literal with duplicates scattered across indices.
  using WideDup = rfl::Literal<"z", "a", "m", "a", "b", "c", "m", "d", "a",
                               "e", "z">;
  static_assert(WideDup::has_duplicates());
  static_assert(WideDup::value_of<"z">() == 0);
  static_assert(WideDup::value_of<"a">() == 1);
  static_assert(WideDup::value_of<"m">() == 2);
  static_assert(WideDup::value_of<"e">() == 9);

  const auto wide_z = WideDup::from_string("z");
  ASSERT_TRUE(wide_z.has_value()) << wide_z.error().what();
  EXPECT_EQ(wide_z.value().value(), 0);

  const auto wide_a = WideDup::from_string("a");
  ASSERT_TRUE(wide_a.has_value()) << wide_a.error().what();
  EXPECT_EQ(wide_a.value().value(), 1);

  const auto wide_m = WideDup::from_string("m");
  ASSERT_TRUE(wide_m.has_value()) << wide_m.error().what();
  EXPECT_EQ(wide_m.value().value(), 2);

  const auto wide_e = WideDup::from_string("e");
  ASSERT_TRUE(wide_e.has_value()) << wide_e.error().what();
  EXPECT_EQ(wide_e.value().value(), 9);
}

TEST(json, test_literal_contains_any_and_all) {
  using Empty = rfl::Literal<>;
  using SmallSub = rfl::Literal<"b", "d">;
  using SmallSup = rfl::Literal<"a", "b", "c", "d", "e">;
  using SmallDisjoint = rfl::Literal<"x", "y">;
  using SmallDup = rfl::Literal<"b", "b", "d">;
  using WideA = rfl::Literal<"i", "g", "e", "c", "a", "b", "d", "f", "h", "j">;
  using WideB = rfl::Literal<"j", "h", "f", "d", "b", "a", "c", "e", "g", "i">;
  using WideSub =
      rfl::Literal<"a", "b", "c", "d", "e", "f", "g", "h", "i">;
  using WideOverlap =
      rfl::Literal<"k", "l", "m", "n", "o", "p", "q", "r", "j">;
  using WideDisjoint =
      rfl::Literal<"k", "l", "m", "n", "o", "p", "q", "r", "s">;
  using WideWithDup =
      rfl::Literal<"a", "a", "b", "c", "d", "e", "f", "g", "h", "i", "j">;

  // Empty cases.
  static_assert(!Empty::contains_any<Empty>());
  static_assert(!Empty::contains_any<SmallSub>());
  static_assert(!SmallSub::contains_any<Empty>());
  static_assert(!Empty::contains_any<WideA>());
  static_assert(!WideA::contains_any<Empty>());
  static_assert(Empty::contains_all<Empty>());
  static_assert(Empty::contains_all<SmallSub>());
  static_assert(Empty::contains_all<WideA>());
  static_assert(!SmallSub::contains_all<Empty>());
  static_assert(!WideA::contains_all<Empty>());

  // Small vs Small.
  static_assert(SmallSub::contains_any<SmallSup>());
  static_assert(SmallSup::contains_any<SmallSub>());
  static_assert(!SmallSub::contains_any<SmallDisjoint>());
  static_assert(SmallSub::contains_all<SmallSup>());
  static_assert(!SmallSup::contains_all<SmallSub>());
  static_assert(SmallDup::contains_all<SmallSup>());
  static_assert(SmallDup::contains_all<SmallSub>());

  // Small vs Wide and Wide vs Small.
  static_assert(SmallSub::contains_any<WideA>());
  static_assert(WideA::contains_any<SmallSub>());
  static_assert(!SmallDisjoint::contains_any<WideA>());
  static_assert(!WideA::contains_any<SmallDisjoint>());
  static_assert(SmallSub::contains_all<WideA>());
  static_assert(!WideA::contains_all<SmallSub>());
  static_assert(SmallDup::contains_all<WideA>());

  // Wide vs Wide (equal in different orders, subset/superset, overlap,
  // disjoint, duplicates).
  static_assert(WideA::contains_any<WideB>());
  static_assert(WideA::contains_all<WideB>());
  static_assert(WideB::contains_all<WideA>());
  static_assert(WideSub::contains_all<WideA>());
  static_assert(!WideA::contains_all<WideSub>());
  static_assert(WideA::contains_any<WideOverlap>());
  static_assert(!WideA::contains_all<WideOverlap>());
  static_assert(!WideOverlap::contains_all<WideA>());
  static_assert(!WideA::contains_any<WideDisjoint>());
  static_assert(!WideA::contains_all<WideDisjoint>());
  static_assert(WideWithDup::contains_all<WideA>());
  static_assert(WideA::contains_all<WideWithDup>());

  // Runtime empty Literal behavior.
  Empty e;
  EXPECT_EQ(Empty::size(), 0U);
  EXPECT_TRUE(Empty::names().empty());
  EXPECT_TRUE(Empty::strings().empty());
  EXPECT_FALSE(Empty::contains("a"));
  EXPECT_FALSE(Empty::from_string("a").has_value());
  EXPECT_FALSE(Empty::from_value(0).has_value());
  EXPECT_TRUE(e.str().empty());
  EXPECT_TRUE(e.name().empty());
}

TEST(json, test_literal_comparisons_and_visit) {
  using A = rfl::Literal<"charlie", "alpha", "bravo">;
  using B = rfl::Literal<"alpha", "delta", "charlie_very_long_name_for_no_sso">;

  // Implicit construction and assignment from std::string remain supported.
  static_assert(std::is_convertible_v<std::string, A>);
  A from_std_str = std::string("bravo");
  EXPECT_EQ(from_std_str.value(), 2);
  from_std_str = std::string("alpha");
  EXPECT_EQ(from_std_str.value(), 1);

  // Constexpr comparisons (same-type by index, cross-type & strings by name).
  constexpr auto a_charlie = A::make<"charlie">();
  constexpr auto a_alpha = A::from_name<"alpha">();
  constexpr auto b_alpha = B::make<"alpha">();
  constexpr auto b_long = B::make<"charlie_very_long_name_for_no_sso">();

  static_assert(a_charlie < a_alpha);  // index 0 < index 1
  static_assert(a_alpha == b_alpha);
  static_assert(a_alpha != b_long);
  static_assert(a_charlie < b_long);  // "charlie" < "charlie_very_long..."
  static_assert(b_long > a_charlie);
  static_assert(a_alpha == "alpha");
  static_assert("alpha" == a_alpha);
  static_assert(a_alpha == std::string_view("alpha"));
  static_assert(std::string_view("alpha") == a_alpha);
  static_assert((a_alpha <=> "bravo") == std::strong_ordering::less);
  static_assert((a_charlie <=> std::string_view("bravo")) ==
                std::strong_ordering::greater);

  const std::string alpha_str = "alpha";
  const std::string delta_str = "delta";
  char alpha_buf[16] = "alpha";
  EXPECT_EQ(a_alpha, alpha_str);
  EXPECT_EQ(alpha_str, a_alpha);
  EXPECT_EQ(a_alpha, alpha_buf);
  EXPECT_LT(a_alpha, delta_str);
  EXPECT_GT(delta_str, a_alpha);
  EXPECT_EQ((a_alpha <=> alpha_str), std::strong_ordering::equal);
  EXPECT_EQ((b_long <=> std::string("charlie_very_long_name_for_no_sso")),
            std::strong_ordering::equal);

  // rfl::visit on both small and wide Literals.
  using WideVisit = rfl::Literal<"v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7",
                                 "v8", "v9", "v10">;
  const auto visitor = [](const auto _lit) { return _lit.str(); };
  EXPECT_EQ(rfl::visit(visitor, a_alpha), "alpha");
  EXPECT_EQ(rfl::visit(visitor, WideVisit::make<"v0">()), "v0");
  EXPECT_EQ(rfl::visit(visitor, WideVisit::make<"v9">()), "v9");
  EXPECT_EQ(rfl::visit(visitor, WideVisit::make<"v10">()), "v10");
}

}  // namespace test_literal
