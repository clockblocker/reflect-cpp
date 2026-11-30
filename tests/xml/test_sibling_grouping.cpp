#include <gtest/gtest.h>

#include <map>
#include <pugixml.hpp>
#include <rfl.hpp>
#include <rfl/xml.hpp>
#include <string>
#include <vector>

namespace test_sibling_grouping {

struct MultiVec {
  std::vector<int> a;
  std::vector<std::string> b;
  std::vector<int> c;
};

struct WithExtraFields {
  std::string title;
  std::string xml_content;
  rfl::ExtraFields<std::vector<int>> extra;
};

struct WithAttrAndContent {
  std::string xml_content;
  rfl::Attribute<std::string> id;
  rfl::Attribute<int> version;
  std::vector<int> nums;
  std::vector<std::string> tags;
};

struct AttributesOnly {
  rfl::Attribute<std::string> name;
  rfl::Attribute<int> count;
  std::vector<int> items;
};

using FieldVarWithVec =
    rfl::Variant<rfl::Field<"nums", std::vector<int>>,
                 rfl::Field<"label", std::string>>;

struct ScalarSameName {
  std::string item;
};

struct VecSameName {
  std::vector<int> item;
};

TEST(xml, test_multi_vec_small_contiguous_and_interleaved) {
  // Small contiguous (<= 8 element children, stack path).
  const std::string contiguous_xml =
      "<MultiVec>"
      "<a>1</a><a>2</a>"
      "<b>x</b><b>y</b>"
      "<c>10</c>"
      "</MultiVec>";
  const auto res1 = rfl::xml::read<MultiVec>(contiguous_xml);
  ASSERT_TRUE(res1.has_value()) << res1.error().what();
  EXPECT_EQ(res1.value().a, (std::vector<int>{1, 2}));
  EXPECT_EQ(res1.value().b, (std::vector<std::string>{"x", "y"}));
  EXPECT_EQ(res1.value().c, (std::vector<int>{10}));

  // Small interleaved (<= 8 element children, stack scatter path).
  const std::string interleaved_xml =
      "<MultiVec>"
      "<a>1</a><b>x</b><a>2</a><c>10</c><b>y</b><a>3</a><c>20</c>"
      "</MultiVec>";
  const auto res2 = rfl::xml::read<MultiVec>(interleaved_xml);
  ASSERT_TRUE(res2.has_value()) << res2.error().what();
  EXPECT_EQ(res2.value().a, (std::vector<int>{1, 2, 3}));
  EXPECT_EQ(res2.value().b, (std::vector<std::string>{"x", "y"}));
  EXPECT_EQ(res2.value().c, (std::vector<int>{10, 20}));
}

TEST(xml, test_multi_vec_heap_spill_boundaries) {
  // Exactly 8 elements (stack limit), interleaved.
  const std::string exact_eight =
      "<MultiVec>"
      "<a>1</a><b>x</b><a>2</a><b>y</b><a>3</a><b>z</b><a>4</a><c>9</c>"
      "</MultiVec>";
  const auto res_eight = rfl::xml::read<MultiVec>(exact_eight);
  ASSERT_TRUE(res_eight.has_value()) << res_eight.error().what();
  EXPECT_EQ(res_eight.value().a, (std::vector<int>{1, 2, 3, 4}));
  EXPECT_EQ(res_eight.value().b, (std::vector<std::string>{"x", "y", "z"}));
  EXPECT_EQ(res_eight.value().c, (std::vector<int>{9}));

  // Interleaving begins BEFORE the 8-element heap spill boundary.
  const std::string interleave_before_spill =
      "<MultiVec>"
      "<a>1</a><b>x</b><a>2</a><b>y</b><a>3</a><b>z</b><a>4</a><b>w</b>"
      "<a>5</a><c>100</c><b>v</b><c>200</c>"
      "</MultiVec>";
  const auto res_before = rfl::xml::read<MultiVec>(interleave_before_spill);
  ASSERT_TRUE(res_before.has_value()) << res_before.error().what();
  EXPECT_EQ(res_before.value().a, (std::vector<int>{1, 2, 3, 4, 5}));
  EXPECT_EQ(res_before.value().b,
            (std::vector<std::string>{"x", "y", "z", "w", "v"}));
  EXPECT_EQ(res_before.value().c, (std::vector<int>{100, 200}));

  // Contiguous through the first 10 elements, then interleaved AFTER heap spill
  // (exercises reconstructing raw_group_ids from contiguous heap groups).
  const std::string interleave_after_spill =
      "<MultiVec>"
      "<a>1</a><a>2</a><a>3</a><a>4</a><a>5</a>"
      "<b>p</b><b>q</b><b>r</b><b>s</b><b>t</b>"
      "<a>6</a><c>7</c><b>u</b><a>8</a>"
      "</MultiVec>";
  const auto res_after = rfl::xml::read<MultiVec>(interleave_after_spill);
  ASSERT_TRUE(res_after.has_value()) << res_after.error().what();
  EXPECT_EQ(res_after.value().a, (std::vector<int>{1, 2, 3, 4, 5, 6, 8}));
  EXPECT_EQ(res_after.value().b,
            (std::vector<std::string>{"p", "q", "r", "s", "t", "u"}));
  EXPECT_EQ(res_after.value().c, (std::vector<int>{7}));
}

TEST(xml, test_multi_vec_large_scale_interleaved) {
  std::string xml = "<MultiVec>";
  std::vector<int> expected_a;
  std::vector<std::string> expected_b;
  std::vector<int> expected_c;
  for (int i = 0; i < 100; ++i) {
    xml += "<a>" + std::to_string(i) + "</a>";
    xml += "<b>s" + std::to_string(i) + "</b>";
    xml += "<c>" + std::to_string(i * 10) + "</c>";
    expected_a.push_back(i);
    expected_b.push_back("s" + std::to_string(i));
    expected_c.push_back(i * 10);
  }
  xml += "</MultiVec>";

  const auto res = rfl::xml::read<MultiVec>(xml);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res.value().a, expected_a);
  EXPECT_EQ(res.value().b, expected_b);
  EXPECT_EQ(res.value().c, expected_c);
}

TEST(xml, test_map_of_vectors_scale_and_hash_index) {
  using MapOfVecs = std::map<std::string, std::vector<int>>;

  // 1) Single key with 250 repeated sibling elements.
  {
    std::string xml = "<root>";
    std::vector<int> expected;
    for (int i = 0; i < 250; ++i) {
      xml += "<items>" + std::to_string(i) + "</items>";
      expected.push_back(i);
    }
    xml += "</root>";

    const auto res = rfl::xml::read<MapOfVecs>(xml);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    ASSERT_EQ(res.value().size(), 1u);
    EXPECT_EQ(res.value().at("items"), expected);
  }

  // 2) 30 distinct keys (> linear-scan threshold of 16, exercising hash index)
  //    x 10 items each = 300 elements, both contiguous and interleaved.
  for (const bool interleaved : {false, true}) {
    std::string xml = "<root>";
    if (!interleaved) {
      for (int k = 0; k < 30; ++k) {
        const std::string tag = "k" + std::to_string(k);
        for (int i = 0; i < 10; ++i) {
          xml += "<" + tag + ">" + std::to_string(k * 100 + i) + "</" + tag +
                 ">";
        }
      }
    } else {
      for (int i = 0; i < 10; ++i) {
        for (int k = 0; k < 30; ++k) {
          const std::string tag = "k" + std::to_string(k);
          xml += "<" + tag + ">" + std::to_string(k * 100 + i) + "</" + tag +
                 ">";
        }
      }
    }
    xml += "</root>";

    const auto res = rfl::xml::read<MapOfVecs>(xml);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    ASSERT_EQ(res.value().size(), 30u);
    for (int k = 0; k < 30; ++k) {
      const std::string tag = "k" + std::to_string(k);
      std::vector<int> expected;
      for (int i = 0; i < 10; ++i) {
        expected.push_back(k * 100 + i);
      }
      EXPECT_EQ(res.value().at(tag), expected)
          << "Mismatch for key " << tag
          << (interleaved ? " (interleaved)" : " (contiguous)");
    }
  }
}

TEST(xml, test_extra_fields_preserves_first_occurrence_order) {
  std::string body;
  // 25 distinct extra keys (> hash-index threshold), interleaved in 2 passes.
  for (int pass = 0; pass < 2; ++pass) {
    for (int k = 24; k >= 0; --k) {
      const std::string tag = "f" + std::to_string(k);
      body += "<" + tag + ">" + std::to_string(pass * 100 + k) + "</" + tag +
              ">";
    }
  }

  // 1) rfl::Object<std::vector<int>> via MapReader.
  {
    const std::string xml = "<root>" + body + "</root>";
    const auto res = rfl::xml::read<rfl::Object<std::vector<int>>>(xml);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    ASSERT_EQ(res.value().size(), 25u);

    size_t idx = 0;
    for (const auto& [key, vals] : res.value()) {
      const int k = 24 - static_cast<int>(idx);
      EXPECT_EQ(key, "f" + std::to_string(k));
      EXPECT_EQ(vals, (std::vector<int>{k, 100 + k}));
      ++idx;
    }
  }

  // 2) rfl::ExtraFields<std::vector<int>> via ViewReader.
  {
    const std::string xml =
        "<WithExtraFields><title>report</title>" + body + "</WithExtraFields>";
    const auto res = rfl::xml::read<WithExtraFields>(xml);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().title, "report");
    ASSERT_EQ(res.value().extra.size(), 25u);

    size_t idx = 0;
    for (const auto& [key, vals] : res.value().extra) {
      const int k = 24 - static_cast<int>(idx);
      EXPECT_EQ(key, "f" + std::to_string(k));
      EXPECT_EQ(vals, (std::vector<int>{k, 100 + k}));
      ++idx;
    }
  }
}

TEST(xml, test_attributes_xml_content_and_interleaved_vectors) {
  const std::string xml =
      "<WithAttrAndContent id=\"doc-1\" version=\"3\">"
      "Main text"
      "<nums>1</nums>"
      "<tags>alpha</tags>"
      "<nums>2</nums>"
      "<tags>beta</tags>"
      "<nums>3</nums>"
      "</WithAttrAndContent>";

  const auto res = rfl::xml::read<WithAttrAndContent>(xml);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res.value().xml_content, "Main text");
  EXPECT_EQ(res.value().id(), "doc-1");
  EXPECT_EQ(res.value().version(), 3);
  EXPECT_EQ(res.value().nums, (std::vector<int>{1, 2, 3}));
  EXPECT_EQ(res.value().tags, (std::vector<std::string>{"alpha", "beta"}));
}

TEST(xml, test_zero_and_single_element_objects) {
  // Zero element children (attributes only, empty vector omitted).
  const auto res_zero = rfl::xml::read<AttributesOnly>(
      "<AttributesOnly name=\"empty\" count=\"0\" />");
  ASSERT_TRUE(res_zero.has_value()) << res_zero.error().what();
  EXPECT_EQ(res_zero.value().name(), "empty");
  EXPECT_EQ(res_zero.value().count(), 0);
  EXPECT_TRUE(res_zero.value().items.empty());

  // Single element child (1-element vector).
  const auto res_one = rfl::xml::read<AttributesOnly>(
      "<AttributesOnly name=\"single\" count=\"1\"><items>42</items>"
      "</AttributesOnly>");
  ASSERT_TRUE(res_one.has_value()) << res_one.error().what();
  EXPECT_EQ(res_one.value().name(), "single");
  EXPECT_EQ(res_one.value().count(), 1);
  EXPECT_EQ(res_one.value().items, (std::vector<int>{42}));
}

TEST(xml, test_field_variant_with_vector) {
  const auto res = rfl::xml::read<FieldVarWithVec>(
      "<root><nums>10</nums><nums>20</nums><nums>30</nums></root>");
  ASSERT_TRUE(res.has_value()) << res.error().what();
  const auto* field =
      rfl::get_if<rfl::Field<"nums", std::vector<int>>>(&res.value());
  ASSERT_NE(field, nullptr);
  EXPECT_EQ(field->value(), (std::vector<int>{10, 20, 30}));
}

TEST(xml, test_get_field_from_grouped_array) {
  pugi::xml_document doc;
  ASSERT_TRUE(doc.load_string(
      "<root><item>a</item><other>x</other><item>b</item><item>c</item></root>"));

  const rfl::xml::Reader reader;
  const auto obj_res =
      reader.to_object(rfl::xml::Reader::InputVarType(doc.child("root")));
  ASSERT_TRUE(obj_res.has_value()) << obj_res.error().what();

  struct InspectObjectReader {
    const rfl::xml::Reader* r;
    std::vector<std::string>* seen_keys;
    std::vector<std::string>* item_values;
    bool* oob_rejected;
    bool* single_oob_rejected;

    void read(const std::string_view& _name,
              const rfl::xml::Reader::InputVarType& _var) const {
      seen_keys->emplace_back(_name);
      const auto arr = r->to_array(_var);
      ASSERT_TRUE(arr.has_value()) << arr.error().what();
      if (_name == "item") {
        for (size_t i = 0; i < 3; ++i) {
          const auto f = r->get_field_from_array(i, *arr);
          ASSERT_TRUE(f.has_value()) << f.error().what();
          const auto v = r->to_basic_type<std::string>(*f);
          ASSERT_TRUE(v.has_value()) << v.error().what();
          item_values->push_back(*v);
        }
        const auto oob = r->get_field_from_array(3, *arr);
        *oob_rejected = !oob.has_value() &&
                        oob.error().what().find("out of bounds") !=
                            std::string::npos;
      } else if (_name == "other") {
        const auto f0 = r->get_field_from_array(0, *arr);
        ASSERT_TRUE(f0.has_value()) << f0.error().what();
        const auto v0 = r->to_basic_type<std::string>(*f0);
        ASSERT_TRUE(v0.has_value()) << v0.error().what();
        EXPECT_EQ(*v0, "x");
        const auto f1 = r->get_field_from_array(1, *arr);
        *single_oob_rejected = !f1.has_value();
      }
    }
  };

  std::vector<std::string> seen_keys;
  std::vector<std::string> item_values;
  bool oob_rejected = false;
  bool single_oob_rejected = false;

  const InspectObjectReader inspector{&reader, &seen_keys, &item_values,
                                      &oob_rejected, &single_oob_rejected};
  const auto err = reader.read_object(inspector, *obj_res);
  EXPECT_FALSE(err.has_value());
  EXPECT_EQ(seen_keys, (std::vector<std::string>{"item", "other"}));
  EXPECT_EQ(item_values, (std::vector<std::string>{"a", "b", "c"}));
  EXPECT_TRUE(oob_rejected);
  EXPECT_TRUE(single_oob_rejected);
}

TEST(xml, test_comments_across_stack_spill_boundary) {
  auto count_comments = [](const pugi::xml_node& _root) {
    size_t count = 0;
    for (auto child = _root.first_child(); child;
         child = child.next_sibling()) {
      if (child.type() == pugi::node_comment) {
        ++count;
      }
    }
    return count;
  };

  // 1) <= 8 element children with > 8 total DOM children due to comments
  //    (verifies comments are skipped on the stack path without spilling).
  {
    const std::string xml =
        "<MultiVec>"
        "<!-- lead -->"
        "<a>1</a><!-- c1 --><b>x</b><!-- c2 --><a>2</a>"
        "<!-- c3 --><!-- c4 -->"
        "<b>y</b><c>7</c>"
        "<!-- tail -->"
        "</MultiVec>";

    const auto str_res = rfl::xml::read<MultiVec>(xml);
    ASSERT_TRUE(str_res.has_value()) << str_res.error().what();
    EXPECT_EQ(str_res.value().a, (std::vector<int>{1, 2}));
    EXPECT_EQ(str_res.value().b, (std::vector<std::string>{"x", "y"}));
    EXPECT_EQ(str_res.value().c, (std::vector<int>{7}));

    pugi::xml_document doc;
    ASSERT_TRUE(
        doc.load_string(xml.c_str(), pugi::parse_default | pugi::parse_comments));
    const auto root = doc.child("MultiVec");
    ASSERT_EQ(count_comments(root), 6u);

    const auto dom_res =
        rfl::xml::read<MultiVec>(rfl::xml::Reader::InputVarType(root));
    ASSERT_TRUE(dom_res.has_value()) << dom_res.error().what();
    EXPECT_EQ(dom_res.value().a, (std::vector<int>{1, 2}));
    EXPECT_EQ(dom_res.value().b, (std::vector<std::string>{"x", "y"}));
    EXPECT_EQ(dom_res.value().c, (std::vector<int>{7}));
  }

  // 2) Comments interspersed across the kSmallSiblingCap (= 8) stack-spill
  //    boundary: 6 elements + 4 comments + 4 more elements, with comments
  //    before the first element, at the 8->9 spill boundary, and after spill.
  {
    const std::string xml =
        "<MultiVec>"
        "<!-- leading -->"
        "<a>1</a><!-- c1 --><b>x</b><!-- c2 --><a>2</a><b>y</b><a>3</a><b>z</b>"
        "<!-- c3 --><!-- c4 --><!-- c5 --><!-- c6 -->"
        "<a>4</a><b>w</b><!-- at-spill --><a>5</a><!-- after-spill --><c>99</c>"
        "<!-- trailing -->"
        "</MultiVec>";

    const auto str_res = rfl::xml::read<MultiVec>(xml);
    ASSERT_TRUE(str_res.has_value()) << str_res.error().what();
    EXPECT_EQ(str_res.value().a, (std::vector<int>{1, 2, 3, 4, 5}));
    EXPECT_EQ(str_res.value().b,
              (std::vector<std::string>{"x", "y", "z", "w"}));
    EXPECT_EQ(str_res.value().c, (std::vector<int>{99}));

    pugi::xml_document doc;
    ASSERT_TRUE(
        doc.load_string(xml.c_str(), pugi::parse_default | pugi::parse_comments));
    const auto root = doc.child("MultiVec");
    ASSERT_EQ(count_comments(root), 10u);

    const auto dom_res =
        rfl::xml::read<MultiVec>(rfl::xml::Reader::InputVarType(root));
    ASSERT_TRUE(dom_res.has_value()) << dom_res.error().what();
    EXPECT_EQ(dom_res.value().a, (std::vector<int>{1, 2, 3, 4, 5}));
    EXPECT_EQ(dom_res.value().b,
              (std::vector<std::string>{"x", "y", "z", "w"}));
    EXPECT_EQ(dom_res.value().c, (std::vector<int>{99}));
  }
}

TEST(xml, test_same_name_attribute_and_child_element) {
  // 1) High-level read: child element is dispatched before attribute.
  {
    const std::string xml =
        "<ScalarSameName item=\"from_attr\"><item>from_elem</item>"
        "</ScalarSameName>";
    const auto res = rfl::xml::read<ScalarSameName>(xml);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().item, "from_elem");

    // With NoExtraFields, the same-named attribute is dispatched after the
    // child element and reported as unused.
    const auto strict_res =
        rfl::xml::read<ScalarSameName, rfl::NoExtraFields>(xml);
    EXPECT_FALSE(strict_res.has_value());
  }

  // 2) Vector field with same-named attribute: grouped child elements populate
  //    the vector without being merged with or corrupted by the attribute.
  {
    const std::string xml =
        "<VecSameName item=\"999\"><item>1</item><item>2</item></VecSameName>";
    const auto res = rfl::xml::read<VecSameName>(xml);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().item, (std::vector<int>{1, 2}));
  }

  // 3) Low-level Reader::read_object dispatch verification: child-element
  //    groups arrive first, followed by the same-named attribute separately.
  {
    pugi::xml_document doc;
    ASSERT_TRUE(doc.load_string(
        "<root item=\"attr_val\"><item>e1</item><other>x</other>"
        "<item>e2</item></root>"));

    const rfl::xml::Reader reader;
    const auto obj_res =
        reader.to_object(rfl::xml::Reader::InputVarType(doc.child("root")));
    ASSERT_TRUE(obj_res.has_value()) << obj_res.error().what();

    struct DispatchRecord {
      std::string name;
      bool is_attribute;
      std::vector<std::string> values;
    };

    struct DispatchRecorder {
      const rfl::xml::Reader* r;
      std::vector<DispatchRecord>* records;

      void read(const std::string_view& _name,
                const rfl::xml::Reader::InputVarType& _var) const {
        const auto arr = r->to_array(_var);
        if (arr.has_value()) {
          DispatchRecord rec{std::string(_name), false, {}};
          for (size_t i = 0;; ++i) {
            const auto elem = r->get_field_from_array(i, *arr);
            if (!elem.has_value()) {
              break;
            }
            const auto val = r->to_basic_type<std::string>(*elem);
            ASSERT_TRUE(val.has_value()) << val.error().what();
            rec.values.push_back(*val);
          }
          records->push_back(std::move(rec));
        } else {
          const auto val = r->to_basic_type<std::string>(_var);
          ASSERT_TRUE(val.has_value()) << val.error().what();
          records->push_back(DispatchRecord{std::string(_name), true, {*val}});
        }
      }
    };

    std::vector<DispatchRecord> records;
    const DispatchRecorder recorder{&reader, &records};
    const auto err = reader.read_object(recorder, *obj_res);
    EXPECT_FALSE(err.has_value());

    ASSERT_EQ(records.size(), 3u);
    EXPECT_EQ(records[0].name, "item");
    EXPECT_FALSE(records[0].is_attribute);
    EXPECT_EQ(records[0].values, (std::vector<std::string>{"e1", "e2"}));

    EXPECT_EQ(records[1].name, "other");
    EXPECT_FALSE(records[1].is_attribute);
    EXPECT_EQ(records[1].values, (std::vector<std::string>{"x"}));

    EXPECT_EQ(records[2].name, "item");
    EXPECT_TRUE(records[2].is_attribute);
    EXPECT_EQ(records[2].values, (std::vector<std::string>{"attr_val"}));
  }
}

}  // namespace test_sibling_grouping
