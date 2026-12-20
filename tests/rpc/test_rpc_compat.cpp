#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/rpc.hpp>
#include <rfl/rpc/Manifest.hpp>
#include <rfl/rpc/compat.hpp>
#include <string>
#include <vector>

namespace test_rpc_compat {

// ---------------------------------------------------------------------------
// Real C++ DTOs & Procedures for end-to-end `to_manifest` compatibility tests
// ---------------------------------------------------------------------------

struct GetGainReqV1 {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>,
                 rfl::Size<rfl::Maximum<64>>>
      channel;
};

struct GetGainReqV2Safe {
  // Wider input bounds + new optional input field -> backwards compatible!
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>,
                 rfl::Size<rfl::Maximum<128>>>
      channel;
  std::optional<bool> include_peak;
};

struct GetGainReqV2Breaking {
  // Tighter input bound + new required field -> breaking!
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<3>>,
                 rfl::Size<rfl::Maximum<32>>>
      channel;
  bool required_flag = false;
};

struct GetGainRespV1 {
  rfl::Validator<double, rfl::Minimum<-100.0>, rfl::Maximum<20.0>> gain_db;
  bool muted = false;
};

struct GetGainRespV2Safe {
  // Narrower output bounds -> backwards compatible!
  rfl::Validator<double, rfl::Minimum<-60.0>, rfl::Maximum<12.0>> gain_db;
  bool muted = false;
};

struct GetGainRespV2Breaking {
  // Wider output bounds + dropped required field (`muted` became optional) -> breaking!
  rfl::Validator<double, rfl::Minimum<-120.0>, rfl::Maximum<30.0>> gain_db;
  std::optional<bool> muted;
};

struct NotFoundErr {
  std::string channel;
};

struct BusyErr {
  int retry_after_ms = 0;
};

struct PingResp {
  std::string pong;
};

using GetGainV1 =
    rfl::rpc::Procedure<"audio.getGain", GetGainReqV1, GetGainRespV1,
                        NotFoundErr>;
using GetGainV2Safe =
    rfl::rpc::Procedure<"audio.getGain", GetGainReqV2Safe, GetGainRespV2Safe,
                        NotFoundErr>;
using GetGainV2Break =
    rfl::rpc::Procedure<"audio.getGain", GetGainReqV2Breaking,
                        GetGainRespV2Breaking, NotFoundErr, BusyErr>;
using PingProc = rfl::rpc::Procedure<"sys.ping", rfl::Nothing, PingResp>;

struct GetGainReqDocV1 {
  rfl::Description<"Channel identifier",
                   rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>,
                                  rfl::Size<rfl::Maximum<64>>>>
      channel;
};

struct GetGainReqDocV2 {
  rfl::Description<"Rewritten human prose",
                   rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>,
                                  rfl::Size<rfl::Maximum<64>>>>
      channel;
};

using GetGainDocV1 =
    rfl::rpc::Procedure<"audio.getGain", GetGainReqDocV1, GetGainRespV1,
                        NotFoundErr>;
using GetGainDocV2 =
    rfl::rpc::Procedure<"audio.getGain", GetGainReqDocV2, GetGainRespV1,
                        NotFoundErr>;

TEST(rpc_compat, cpp_to_manifest_safe_evolution_and_prose_edits) {
  using GroupV1 = rfl::rpc::Group<GetGainV1>;
  using GroupV2 = rfl::rpc::Group<GetGainV2Safe, PingProc>;

  // 1. Identical manifests pass cleanly
  const std::string m1 = rfl::rpc::to_manifest<GroupV1>();
  const auto same = rfl::rpc::check_manifest_compatibility(m1, m1);
  ASSERT_TRUE(same.has_value()) << same.error().what();
  EXPECT_TRUE(same->ok()) << same->format();
  EXPECT_FALSE(same->has_breaking());

  // 2. Prose-only documentation changes pass cleanly
  const std::string m_doc1 =
      rfl::rpc::to_manifest<rfl::rpc::Group<GetGainDocV1>>();
  const std::string m_doc2 =
      rfl::rpc::to_manifest<rfl::rpc::Group<GetGainDocV2>>();
  EXPECT_NE(m_doc1, m_doc2);
  const auto prose_only = rfl::rpc::check_manifest_compatibility(m_doc1, m_doc2);
  ASSERT_TRUE(prose_only.has_value()) << prose_only.error().what();
  EXPECT_TRUE(prose_only->ok()) << prose_only->format();

  // 3. Wider input bounds + optional input + narrower output + new procedure -> safe
  const std::string m2 = rfl::rpc::to_manifest<GroupV2>();
  const auto evolved = rfl::rpc::check_manifest_compatibility(m1, m2);
  ASSERT_TRUE(evolved.has_value()) << evolved.error().what();
  EXPECT_TRUE(evolved->ok()) << evolved->format();
}

TEST(rpc_compat, cpp_to_manifest_detects_breaking_changes) {
  using GroupV1 = rfl::rpc::Group<GetGainV1, PingProc>;
  using GroupV2 = rfl::rpc::Group<GetGainV2Break>;

  const std::string m1 = rfl::rpc::to_manifest<GroupV1>();
  const std::string m2 = rfl::rpc::to_manifest<GroupV2>();
  const auto report = rfl::rpc::check_manifest_compatibility(m1, m2);
  ASSERT_TRUE(report.has_value()) << report.error().what();
  EXPECT_FALSE(report->ok());
  EXPECT_TRUE(report->has_breaking());

  const std::string text = report->format();
  EXPECT_NE(text.find("audio.getGain.payload.channel.allOf[0]: minLength"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("audio.getGain.payload.channel.allOf[1]: maxLength"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("audio.getGain.payload.required_flag: now required"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("audio.getGain.success.gain_db.allOf[0]: minimum"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("audio.getGain.success.gain_db.allOf[1]: maximum"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("audio.getGain.success.muted: no longer guaranteed"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("audio.getGain.error.BusyErr"), std::string::npos)
      << text;
  EXPECT_NE(text.find("sys.ping: removed"), std::string::npos) << text;
}

TEST(rpc_compat, recursive_defs_arrays_extension_keys_and_object_size_bounds) {
  const std::string base = R"({
    "manifestVersion": 1,
    "procedures": [
      {
        "name": "Tree",
        "kind": "unary",
        "payload": {
          "type": "object",
          "properties": {
            "children": { "type": "array", "items": { "$ref": "#/$defs/Node" } }
          }
        },
        "success": {
          "type": "object",
          "properties": { "status": { "enum": ["ok", "partial"] } },
          "required": ["status"],
          "additionalProperties": false
        },
        "errors": [
          {
            "tag": "Missing",
            "schema": {
              "type": "object",
              "properties": { "key": { "type": "string" } },
              "required": ["key"]
            }
          }
        ]
      },
      {
        "name": "Listen",
        "kind": "stream",
        "chunk": { "type": "integer", "minimum": 0 }
      }
    ],
    "$defs": {
      "Node": {
        "type": "object",
        "properties": {
          "count": { "type": "integer", "minimum": 0 },
          "next": { "anyOf": [ { "$ref": "#/$defs/Node" }, { "type": "null" } ] }
        },
        "required": [],
        "minProperties": 1,
        "maxProperties": 3,
        "additionalProperties": { "type": "integer" }
      }
    }
  })";

  // Same recursive manifest terminates cleanly with 0 issues
  const auto self_check = rfl::rpc::check_manifest_compatibility(base, base);
  ASSERT_TRUE(self_check.has_value()) << self_check.error().what();
  EXPECT_TRUE(self_check->ok()) << self_check->format();

  // Breaking recursive payload + output + stream + error mutations
  const std::string broken = R"({
    "manifestVersion": 1,
    "procedures": [
      {
        "name": "Tree",
        "kind": "unary",
        "payload": {
          "type": "object",
          "properties": {
            "children": { "type": "array", "items": { "$ref": "#/$defs/Node" } }
          }
        },
        "success": {
          "type": "object",
          "properties": {
            "status": { "enum": ["ok", "partial", "denied"] },
            "future": { "type": "boolean" }
          },
          "required": [],
          "additionalProperties": false
        },
        "errors": [
          {
            "tag": "Missing",
            "schema": {
              "type": "object",
              "properties": { "key": { "type": "integer" } },
              "required": ["key"]
            }
          },
          {
            "tag": "NotReady",
            "schema": { "type": "object" }
          }
        ]
      },
      {
        "name": "Listen",
        "kind": "stream",
        "chunk": { "type": "integer", "minimum": -1 }
      }
    ],
    "$defs": {
      "Node": {
        "type": "object",
        "properties": {
          "count": { "type": "integer", "minimum": 1 },
          "next": { "anyOf": [ { "$ref": "#/$defs/Node" }, { "type": "null" } ] }
        },
        "required": ["count"],
        "minProperties": 2,
        "maxProperties": 2,
        "additionalProperties": { "type": "boolean" }
      }
    }
  })";

  const auto res = rfl::rpc::check_manifest_compatibility(base, broken);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  const std::string text = res->format();
  EXPECT_NE(text.find("Tree.payload.children[].count: now required"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("Tree.payload.children[].count: minimum"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("Tree.payload.children[]: minProperties"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("Tree.payload.children[]: maxProperties"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("Tree.payload.children[].*: type"), std::string::npos)
      << text;
  EXPECT_NE(text.find("Tree.success.status: no longer guaranteed"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("Tree.success.status: enum"), std::string::npos) << text;
  EXPECT_NE(text.find("Tree.success.future: added to a closed response"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("Tree.error.Missing.key: type"), std::string::npos)
      << text;
  EXPECT_NE(text.find("Tree.error.NotReady"), std::string::npos) << text;
  EXPECT_NE(text.find("Listen.chunk: minimum"), std::string::npos) << text;
}

TEST(rpc_compat, review_findings_sibling_constraints_and_unknown_keywords) {
  const std::string before = R"({
    "manifestVersion": 1,
    "procedures": [
      {
        "name": "Check",
        "kind": "unary",
        "payload": { "$ref": "#/$defs/Item" },
        "success": null,
        "errors": []
      }
    ],
    "$defs": {
      "Item": {
        "type": "object",
        "properties": { "a": { "type": "string", "pattern": "^[a-z]+$" } }
      }
    }
  })";

  const std::string after = R"({
    "manifestVersion": 1,
    "procedures": [
      {
        "name": "Check",
        "kind": "unary",
        "payload": { "$ref": "#/$defs/Item", "maxProperties": 2 },
        "success": null,
        "errors": []
      }
    ],
    "$defs": {
      "Item": {
        "type": "object",
        "properties": { "a": { "type": "string", "pattern": "^[0-9]+$" } },
        "dependentRequired": { "a": ["b"] }
      }
    }
  })";

  const auto res = rfl::rpc::check_manifest_compatibility(before, after);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_FALSE(res->ok());
  EXPECT_FALSE(res->has_breaking());  // all findings are Review, not Breaking
  const std::string text = res->format();
  EXPECT_NE(text.find("Check.payload: maxProperties changed beside a reference"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("Check.payload: dependentRequired changed outside"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("Check.payload.a: pattern changed"), std::string::npos)
      << text;
}

TEST(rpc_compat, additional_properties_directional_rules_and_invalid_manifests) {
  // Widening input additionalProperties (false -> true) and tightening output
  // additionalProperties (true -> false) are both backwards compatible.
  const std::string before = R"({
    "manifestVersion": 1,
    "procedures": [
      {
        "name": "Op",
        "kind": "unary",
        "payload": { "type": "object", "additionalProperties": false },
        "success": { "type": "object", "additionalProperties": true },
        "errors": []
      }
    ],
    "$defs": {}
  })";
  const std::string after = R"({
    "manifestVersion": 1,
    "procedures": [
      {
        "name": "Op",
        "kind": "unary",
        "payload": { "type": "object", "additionalProperties": true },
        "success": { "type": "object", "additionalProperties": false },
        "errors": []
      }
    ],
    "$defs": {}
  })";
  const auto safe_ap = rfl::rpc::check_manifest_compatibility(before, after);
  ASSERT_TRUE(safe_ap.has_value()) << safe_ap.error().what();
  EXPECT_TRUE(safe_ap->ok()) << safe_ap->format();

  // Reverse direction tightens input and widens output -> both breaking!
  const auto unsafe_ap = rfl::rpc::check_manifest_compatibility(after, before);
  ASSERT_TRUE(unsafe_ap.has_value()) << unsafe_ap.error().what();
  EXPECT_TRUE(unsafe_ap->has_breaking());
  const std::string text = unsafe_ap->format();
  EXPECT_NE(text.find("Op.payload: additionalProperties changed"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("Op.success: additionalProperties changed"),
            std::string::npos)
      << text;

  // Malformed & structurally invalid manifests return rfl::Error
  EXPECT_FALSE(rfl::rpc::check_manifest_compatibility("{bad", before));
  EXPECT_FALSE(rfl::rpc::check_manifest_compatibility(
      before, R"({"manifestVersion":"1","procedures":[]})"));
  EXPECT_FALSE(rfl::rpc::check_manifest_compatibility(
      before, R"({"manifestVersion":1,"$defs":[],"procedures":[]})"));
  EXPECT_FALSE(rfl::rpc::check_manifest_compatibility(
      before, R"({"manifestVersion":1,"procedures":[{"name":"A","kind":"streaming"}]})"));
  EXPECT_FALSE(rfl::rpc::check_manifest_compatibility(
      before, R"({"manifestVersion":1,"procedures":[{"name":"A","kind":"unary","errors":{}}]})"));
  EXPECT_FALSE(rfl::rpc::check_manifest_compatibility(
      before, R"({"manifestVersion":1,"procedures":[{"name":"","kind":"unary"}]})"));
  EXPECT_FALSE(rfl::rpc::check_manifest_compatibility(
      before, R"({"manifestVersion":1,"procedures":[{"name":"A","kind":"unary"},{"name":"A","kind":"unary"}]})"));

  // Unproductive $ref cycle returns rfl::Error
  const std::string cyclic = R"({
    "manifestVersion": 1,
    "procedures": [{"name":"C","kind":"unary","payload":{"$ref":"#/$defs/Loop"}}],
    "$defs": {"Loop": {"$ref":"#/$defs/Loop"}}
  })";
  const auto cyc_res = rfl::rpc::check_manifest_compatibility(cyclic, cyclic);
  EXPECT_FALSE(cyc_res.has_value());

  // Excessive JSON nesting (> 256 levels) returns rfl::Error cleanly without
  // overflowing recursion on both 4-arg and 5-arg `parse_json_dom` builds.
  std::string deep;
  for (int i = 0; i < 300; ++i) deep += R"({"a":)";
  deep += "1";
  for (int i = 0; i < 300; ++i) deep += "}";
  const auto deep_res = rfl::rpc::check_manifest_compatibility(deep, before);
  EXPECT_FALSE(deep_res.has_value());
}

}  // namespace test_rpc_compat
