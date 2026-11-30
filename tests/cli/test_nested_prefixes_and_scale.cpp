#include <gtest/gtest.h>

#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/cli.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace test_nested_prefixes_and_scale {

struct DeepBar {
  std::string baz;
  std::string qux;
};

struct FooGroup {
  DeepBar bar;
  std::string z;
};

struct PrefixCollisionConfig {
  std::string foo_bar;
  std::string foo_bar_baz;
  std::string foo_z;
  FooGroup foo;
  rfl::Rename<"foo/slash", std::string> foo_slash;
  rfl::Rename<"foo0", std::string> foo_zero;
  rfl::Rename<"foo_tail", std::string> foo_tail;
};

TEST(cli, test_prefix_collisions_dash_dot_slash_boundary) {
  // Keys span ASCII '-' (45) < '.' (46) < '/' (47) < '0' (48) < '_' (95):
  //   "foo-bar" < "foo-bar-baz" < "foo-z"
  //     < "foo.bar.baz" < "foo.bar.qux" < "foo.z"
  //     < "foo/slash" < "foo0" < "foo_tail"
  // Verifies lower_bound subtree skipping on "foo." lands strictly at "foo/"
  // without dropping "foo-bar*", "foo.z", or "foo/slash".
  const std::vector<std::string_view> args = {
      "--foo-bar=v1",
      "--foo-bar-baz=v2",
      "--foo-z=v3",
      "--foo.bar.baz=v4",
      "--foo.bar.qux=v5",
      "--foo.z=v6",
      "--foo/slash=v7",
      "--foo0=v8",
      "--foo_tail=v9",
  };
  const auto res = rfl::cli::read<PrefixCollisionConfig>(args);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  const auto& cfg = res.value();
  EXPECT_EQ(cfg.foo_bar, "v1");
  EXPECT_EQ(cfg.foo_bar_baz, "v2");
  EXPECT_EQ(cfg.foo_z, "v3");
  EXPECT_EQ(cfg.foo.bar.baz, "v4");
  EXPECT_EQ(cfg.foo.bar.qux, "v5");
  EXPECT_EQ(cfg.foo.z, "v6");
  EXPECT_EQ(cfg.foo_slash.value(), "v7");
  EXPECT_EQ(cfg.foo_zero.value(), "v8");
  EXPECT_EQ(cfg.foo_tail.value(), "v9");
}

struct OptionalFooGroup {
  std::string bar;
};

struct OptionalPrefixConfig {
  std::string foo_bar;
  std::optional<OptionalFooGroup> foo;
  rfl::Rename<"foo/slash", std::optional<std::string>> foo_slash;
};

TEST(cli, test_optional_prefix_is_empty_boundary) {
  // "--foo-bar" and "--foo/slash" must NOT make optional "--foo" non-empty.
  const std::vector<std::string_view> without_foo = {
      "--foo-bar=hello",
      "--foo/slash=world",
  };
  const auto res1 = rfl::cli::read<OptionalPrefixConfig>(without_foo);
  ASSERT_TRUE(res1.has_value()) << res1.error().what();
  EXPECT_EQ(res1.value().foo_bar, "hello");
  EXPECT_FALSE(res1.value().foo.has_value());
  ASSERT_TRUE(res1.value().foo_slash.value().has_value());
  EXPECT_EQ(res1.value().foo_slash.value().value(), "world");

  // Providing "--foo.bar" populates the optional nested struct.
  const std::vector<std::string_view> with_foo = {
      "--foo-bar=hello",
      "--foo.bar=nested",
      "--foo/slash=world",
  };
  const auto res2 = rfl::cli::read<OptionalPrefixConfig>(with_foo);
  ASSERT_TRUE(res2.has_value()) << res2.error().what();
  EXPECT_EQ(res2.value().foo_bar, "hello");
  ASSERT_TRUE(res2.value().foo.has_value());
  EXPECT_EQ(res2.value().foo->bar, "nested");
  ASSERT_TRUE(res2.value().foo_slash.value().has_value());
  EXPECT_EQ(res2.value().foo_slash.value().value(), "world");
}

struct RecordingObjectReader {
  std::vector<std::pair<std::string, std::string>>* visits;

  void read(const std::string_view _name,
            const rfl::cli::CliVarType& _var) const {
    visits->emplace_back(std::string(_name), _var.path);
  }
};

TEST(cli, test_reader_read_object_exact_key_and_subtree_dedup) {
  // Exact key "foo" AND dotted descendants "foo.a", "foo.b" with intervening
  // "foo-bar" (since '-' < '.'), plus empty-segment keys ".hidden*" and "foo/c".
  const std::map<std::string, std::string> args = {
      {".hidden1", "x"},
      {".hidden2", "y"},
      {"alpha.k1", "1"},
      {"alpha.k2", "2"},
      {"alpha.k3", "3"},
      {"foo", "exact"},
      {"foo-bar", "dash"},
      {"foo-bar.a", "dash-a"},
      {"foo-bar.b", "dash-b"},
      {"foo.a", "dot-a"},
      {"foo.b", "dot-b"},
      {"foo.c.d", "dot-cd"},
      {"foo/c", "slash"},
      {"omega", "last"},
  };

  rfl::cli::Reader reader;
  std::vector<std::pair<std::string, std::string>> root_visits;
  const auto root_err = reader.read_object(
      RecordingObjectReader{&root_visits}, rfl::cli::CliObjectType{&args, ""});
  EXPECT_FALSE(root_err.has_value());

  const std::vector<std::pair<std::string, std::string>> expected_root = {
      {"alpha", "alpha"},
      {"foo", "foo"},
      {"foo-bar", "foo-bar"},
      {"foo/c", "foo/c"},
      {"omega", "omega"},
  };
  EXPECT_EQ(root_visits, expected_root);

  // Nested prefix "foo." with empty-segment and trailing-dot entries.
  const std::map<std::string, std::string> nested_args = {
      {"foo.", "empty-rest"},
      {"foo..skip1", "s1"},
      {"foo..skip2", "s2"},
      {"foo.bar", "1"},
      {"foo.bar-baz", "2"},
      {"foo.bar.sub1", "3"},
      {"foo.bar.sub2", "4"},
      {"foo.only.single", "5"},
      {"foo.tail", "6"},
      {"foo/outside", "7"},
  };
  std::vector<std::pair<std::string, std::string>> foo_visits;
  const auto foo_err = reader.read_object(
      RecordingObjectReader{&foo_visits},
      rfl::cli::CliObjectType{&nested_args, "foo."});
  EXPECT_FALSE(foo_err.has_value());

  const std::vector<std::pair<std::string, std::string>> expected_foo = {
      {"bar", "foo.bar"},
      {"bar-baz", "foo.bar-baz"},
      {"only", "foo.only"},
      {"tail", "foo.tail"},
  };
  EXPECT_EQ(foo_visits, expected_foo);
}

struct ExtraFieldsConfig {
  std::string name;
  rfl::ExtraFields<rfl::Generic> extra;
};

TEST(cli, test_extra_fields_and_no_extra_fields_with_nested_prefixes) {
  const std::vector<std::string_view> args = {
      "--name=svc",
      "--extra-flat=1",
      "--extra-group.a=2",
      "--extra-group.b=3",
  };
  const auto with_extra = rfl::cli::read<ExtraFieldsConfig>(args);
  ASSERT_TRUE(with_extra.has_value()) << with_extra.error().what();
  EXPECT_EQ(with_extra.value().name, "svc");
  EXPECT_EQ(with_extra.value().extra.size(), 2u);

  const auto rejected =
      rfl::cli::read<OptionalFooGroup, rfl::NoExtraFields>(
          {"--bar=ok", "--unknown.a=1", "--unknown.b=2"});
  EXPECT_FALSE(rejected.has_value());
}

enum class Level { debug, info, warn };

struct NetworkConfig {
  std::string host;
  int port;
  bool tls;
  int connect_timeout_ms;
  int read_timeout_ms;
  std::optional<std::string> bind_addr;
};

struct PoolConfig {
  int min_conns;
  int max_conns;
};

struct DatabaseConfig {
  std::string url;
  std::string user;
  std::optional<std::string> schema;
  PoolConfig pool;
  bool ssl_verify;
};

struct LoggingConfig {
  Level level;
  bool json_format;
  bool include_timestamps;
  std::optional<std::string> file;
  std::vector<std::string> tags;
  std::map<std::string, std::string> labels;
};

struct CacheConfig {
  bool enabled;
  int max_entries;
  int ttl_seconds;
  std::optional<std::string> eviction_policy;
  std::string namespace_prefix;
  int shards;
};

// 36 CLI arguments: 8 positionals + 4 short options + 4 nested structs (24 leaves).
struct WideNestedConfig {
  rfl::Description<"Primary input path", rfl::Positional<std::string>> input;
  rfl::Positional<std::string> output;
  rfl::Positional<std::string> mode;
  rfl::Positional<std::string> profile;
  rfl::DefaultVal<rfl::Positional<std::string>> region = "us-east";
  rfl::Positional<std::optional<std::string>> tenant;
  rfl::Positional<std::optional<std::string>> tag_primary;
  rfl::Positional<std::optional<std::string>> tag_secondary;

  rfl::DefaultVal<rfl::Short<"v", bool>> verbose = false;
  rfl::DefaultVal<rfl::Short<"w", int>> workers = 4;
  rfl::Short<"c", std::string> config_file;
  rfl::Short<"e", std::optional<std::string>> env;

  NetworkConfig net;
  DatabaseConfig db;
  LoggingConfig log;
  CacheConfig cache;
};

TEST(cli, test_wide_nested_cli_read_and_exact_usage) {
  const auto synopsis = rfl::cli::usage<WideNestedConfig>("wide_app", false);
  ASSERT_TRUE(synopsis.has_value()) << synopsis.error().what();
  EXPECT_EQ(
      synopsis.value(),
      "Usage: wide_app <input> <output> <mode> <profile> [<region>] "
      "[<tenant>] [<tag-primary>] [<tag-secondary>] "
      "[-v|--verbose[=<bool>]] [-w|--workers=<value>] "
      "-c|--config-file=<value> [-e|--env=<value>] "
      "--net.host=<value> --net.port=<value> --net.tls[=<bool>] "
      "--net.connect-timeout-ms=<value> --net.read-timeout-ms=<value> "
      "[--net.bind-addr=<value>] "
      "--db.url=<value> --db.user=<value> [--db.schema=<value>] "
      "--db.pool.min-conns=<value> --db.pool.max-conns=<value> "
      "--db.ssl-verify[=<bool>] "
      "--log.level=<debug|info|warn> --log.json-format[=<bool>] "
      "--log.include-timestamps[=<bool>] [--log.file=<value>] "
      "--log.tags=<v1,v2,...> --log.labels.<key>=<value> "
      "--cache.enabled[=<bool>] --cache.max-entries=<value> "
      "--cache.ttl-seconds=<value> [--cache.eviction-policy=<value>] "
      "--cache.namespace-prefix=<value> --cache.shards=<value>\n");

  const auto detailed = rfl::cli::usage<WideNestedConfig>("wide_app", true);
  ASSERT_TRUE(detailed.has_value()) << detailed.error().what();
  EXPECT_EQ(
      detailed.value(),
      synopsis.value() +
          "\n"
          "Arguments:\n"
          "  <input>                            Primary input path. Required.\n"
          "  <output>                           Required.\n"
          "  <mode>                             Required.\n"
          "  <profile>                          Required.\n"
          "  <region>\n"
          "  <tenant>\n"
          "  <tag-primary>\n"
          "  <tag-secondary>\n"
          "  -v, --verbose[=<bool>]\n"
          "  -w, --workers=<value>\n"
          "  -c, --config-file=<value>          Required.\n"
          "  -e, --env=<value>\n"
          "  --net.host=<value>                 Required.\n"
          "  --net.port=<value>                 Required.\n"
          "  --net.tls[=<bool>]                 Required.\n"
          "  --net.connect-timeout-ms=<value>   Required.\n"
          "  --net.read-timeout-ms=<value>      Required.\n"
          "  --net.bind-addr=<value>\n"
          "  --db.url=<value>                   Required.\n"
          "  --db.user=<value>                  Required.\n"
          "  --db.schema=<value>\n"
          "  --db.pool.min-conns=<value>        Required.\n"
          "  --db.pool.max-conns=<value>        Required.\n"
          "  --db.ssl-verify[=<bool>]           Required.\n"
          "  --log.level=<debug|info|warn>      Required.\n"
          "  --log.json-format[=<bool>]         Required.\n"
          "  --log.include-timestamps[=<bool>]  Required.\n"
          "  --log.file=<value>\n"
          "  --log.tags=<v1,v2,...>             Required.\n"
          "  --log.labels.<key>=<value>         Required.\n"
          "  --cache.enabled[=<bool>]           Required.\n"
          "  --cache.max-entries=<value>        Required.\n"
          "  --cache.ttl-seconds=<value>        Required.\n"
          "  --cache.eviction-policy=<value>\n"
          "  --cache.namespace-prefix=<value>   Required.\n"
          "  --cache.shards=<value>             Required.\n");

  // Full parse with all 36 options provided.
  const std::vector<std::string_view> full_args = {
      "in.dat",
      "out.dat",
      "sync",
      "prod",
      "eu-west",
      "acme",
      "p1",
      "p2",
      "-v",
      "-w",
      "16",
      "-c",
      "/etc/app.conf",
      "-e",
      "staging",
      "--net.host=api.local",
      "--net.port=8443",
      "--net.tls",
      "--net.connect-timeout-ms=100",
      "--net.read-timeout-ms=5000",
      "--net.bind-addr=0.0.0.0",
      "--db.url=postgres://db",
      "--db.user=admin",
      "--db.schema=public",
      "--db.pool.min-conns=2",
      "--db.pool.max-conns=32",
      "--db.ssl-verify=false",
      "--log.level=warn",
      "--log.json-format",
      "--log.include-timestamps=true",
      "--log.file=/var/log/app.log",
      "--log.tags=api,edge,v2",
      "--log.labels.env=prod",
      "--log.labels.team=core",
      "--cache.enabled",
      "--cache.max-entries=10000",
      "--cache.ttl-seconds=600",
      "--cache.eviction-policy=lru",
      "--cache.namespace-prefix=svc",
      "--cache.shards=8",
  };
  const auto parsed = rfl::cli::read<WideNestedConfig>(full_args);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  const auto& c = parsed.value();
  EXPECT_EQ(c.input.value().value(), "in.dat");
  EXPECT_EQ(c.output.value(), "out.dat");
  EXPECT_EQ(c.mode.value(), "sync");
  EXPECT_EQ(c.profile.value(), "prod");
  EXPECT_EQ(c.region.value().value(), "eu-west");
  EXPECT_EQ(c.tenant.value(), "acme");
  EXPECT_EQ(c.tag_primary.value(), "p1");
  EXPECT_EQ(c.tag_secondary.value(), "p2");
  EXPECT_TRUE(c.verbose.value().value());
  EXPECT_EQ(c.workers.value().value(), 16);
  EXPECT_EQ(c.config_file.value(), "/etc/app.conf");
  EXPECT_EQ(c.env.value(), "staging");
  EXPECT_EQ(c.net.host, "api.local");
  EXPECT_EQ(c.net.port, 8443);
  EXPECT_TRUE(c.net.tls);
  EXPECT_EQ(c.net.connect_timeout_ms, 100);
  EXPECT_EQ(c.net.read_timeout_ms, 5000);
  EXPECT_EQ(c.net.bind_addr, "0.0.0.0");
  EXPECT_EQ(c.db.url, "postgres://db");
  EXPECT_EQ(c.db.user, "admin");
  EXPECT_EQ(c.db.schema, "public");
  EXPECT_EQ(c.db.pool.min_conns, 2);
  EXPECT_EQ(c.db.pool.max_conns, 32);
  EXPECT_FALSE(c.db.ssl_verify);
  EXPECT_EQ(c.log.level, Level::warn);
  EXPECT_TRUE(c.log.json_format);
  EXPECT_TRUE(c.log.include_timestamps);
  EXPECT_EQ(c.log.file, "/var/log/app.log");
  EXPECT_EQ(c.log.tags, (std::vector<std::string>{"api", "edge", "v2"}));
  EXPECT_EQ(c.log.labels.at("env"), "prod");
  EXPECT_EQ(c.log.labels.at("team"), "core");
  EXPECT_TRUE(c.cache.enabled);
  EXPECT_EQ(c.cache.max_entries, 10000);
  EXPECT_EQ(c.cache.ttl_seconds, 600);
  EXPECT_EQ(c.cache.eviction_policy, "lru");
  EXPECT_EQ(c.cache.namespace_prefix, "svc");
  EXPECT_EQ(c.cache.shards, 8);

  // Minimal parse omitting defaults and optionals.
  const std::vector<std::string_view> minimal_args = {
      "in.dat",
      "out.dat",
      "sync",
      "prod",
      "-c",
      "/etc/app.conf",
      "--net.host=api.local",
      "--net.port=8443",
      "--net.tls=false",
      "--net.connect-timeout-ms=100",
      "--net.read-timeout-ms=5000",
      "--db.url=postgres://db",
      "--db.user=admin",
      "--db.pool.min-conns=2",
      "--db.pool.max-conns=32",
      "--db.ssl-verify",
      "--log.level=info",
      "--log.json-format=false",
      "--log.include-timestamps=false",
      "--log.tags=one",
      "--log.labels.k=v",
      "--cache.enabled=false",
      "--cache.max-entries=100",
      "--cache.ttl-seconds=60",
      "--cache.namespace-prefix=p",
      "--cache.shards=1",
  };
  const auto minimal = rfl::cli::read<WideNestedConfig>(minimal_args);
  ASSERT_TRUE(minimal.has_value()) << minimal.error().what();
  EXPECT_EQ(minimal.value().region.value().value(), "us-east");
  EXPECT_FALSE(minimal.value().tenant.value().has_value());
  EXPECT_FALSE(minimal.value().verbose.value().value());
  EXPECT_EQ(minimal.value().workers.value().value(), 4);
  EXPECT_FALSE(minimal.value().env.value().has_value());
}

struct ManyPositionals {
  rfl::Positional<std::string> p01;
  rfl::Positional<std::string> p02;
  rfl::Positional<std::string> p03;
  rfl::Positional<std::string> p04;
  rfl::Positional<std::string> p05;
  rfl::Positional<std::string> p06;
  rfl::Positional<std::string> p07;
  rfl::Positional<std::string> p08;
  rfl::Positional<std::string> p09;
  rfl::Positional<std::string> p10;
  rfl::Positional<std::string> p11;
  rfl::Positional<std::string> p12;
  rfl::Positional<std::string> p13;
  rfl::Positional<std::string> p14;
  rfl::Positional<std::string> p15;
  rfl::Positional<std::string> p16;
  rfl::DefaultVal<rfl::Short<"f", bool>> flag = false;
  rfl::Short<"1", std::optional<int>> numeric_short;
};

TEST(cli, test_many_positionals_and_numeric_short_option) {
  const auto synopsis = rfl::cli::usage<ManyPositionals>("pos_app");
  ASSERT_TRUE(synopsis.has_value()) << synopsis.error().what();
  EXPECT_EQ(
      synopsis.value(),
      "Usage: pos_app <p01> <p02> <p03> <p04> <p05> <p06> <p07> <p08> "
      "<p09> <p10> <p11> <p12> <p13> <p14> <p15> <p16> "
      "[-f|--flag[=<bool>]] [-1|--numeric-short=<value>]\n");

  const std::vector<std::string_view> args = {
      "a01", "a02", "a03", "a04", "a05", "a06", "a07", "a08", "a09",
      "a10", "a11", "a12", "a13", "a14", "a15", "a16", "-f",  "-1",
      "42",
  };
  const auto res = rfl::cli::read<ManyPositionals>(args);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res.value().p01.value(), "a01");
  EXPECT_EQ(res.value().p16.value(), "a16");
  EXPECT_TRUE(res.value().flag.value().value());
  EXPECT_EQ(res.value().numeric_short.value(), 42);
}

}  // namespace test_nested_prefixes_and_scale
