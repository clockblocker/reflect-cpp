#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/from_generic.hpp>
#include <rfl/to_generic.hpp>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace test_from_generic_ptr_reader {

static_assert(std::is_same_v<rfl::generic::Reader::InputVarType, rfl::Generic>);
static_assert(
    std::is_same_v<rfl::generic::Reader::InputArrayType, rfl::Generic::Array>);
static_assert(std::is_same_v<rfl::generic::Reader::InputObjectType,
                             rfl::Generic::Object>);

struct DeepNode {
  int level = 0;
  std::string label;
  std::unique_ptr<DeepNode> next;
};

class ExternalGenericOnly {
 public:
  explicit ExternalGenericOnly(std::string _v) : secret_(std::move(_v)) {}
  const std::string& secret() const { return secret_; }

 private:
  std::string secret_;
};

class AgnosticCustom {
 public:
  explicit AgnosticCustom(int _v) : val_(_v) {}
  int val() const { return val_; }

 private:
  int val_;
};

}  // namespace test_from_generic_ptr_reader

namespace rfl::parsing {

template <class ProcessorsType>
  requires AreReaderAndWriter<generic::Reader, generic::Writer,
                              test_from_generic_ptr_reader::ExternalGenericOnly>
struct Parser<generic::Reader, generic::Writer,
              test_from_generic_ptr_reader::ExternalGenericOnly,
              ProcessorsType> {
  using InputVarType = typename generic::Reader::InputVarType;

  static Result<test_from_generic_ptr_reader::ExternalGenericOnly> read(
      const generic::Reader&, const InputVarType& _var) noexcept {
    return _var.to_string().transform([](std::string _s) {
      return test_from_generic_ptr_reader::ExternalGenericOnly("ext:" + _s);
    });
  }

  template <class P>
  static void write(const generic::Writer& _w,
                    const test_from_generic_ptr_reader::ExternalGenericOnly& _v,
                    const P& _parent) {
    Parent<generic::Writer>::add_value(_w, _v.secret(), _parent);
  }
};

template <class R, class W, class ProcessorsType>
  requires AreReaderAndWriter<R, W,
                              test_from_generic_ptr_reader::AgnosticCustom>
struct Parser<R, W, test_from_generic_ptr_reader::AgnosticCustom,
              ProcessorsType> {
  using InputVarType = typename R::InputVarType;

  static Result<test_from_generic_ptr_reader::AgnosticCustom> read(
      const R& _r, const InputVarType& _var) noexcept {
    return _r.template to_basic_type<int>(_var).transform([](const int _v) {
      return test_from_generic_ptr_reader::AgnosticCustom(_v * 10);
    });
  }

  template <class P>
  static void write(const W& _w,
                    const test_from_generic_ptr_reader::AgnosticCustom& _v,
                    const P& _parent) {
    Parent<W>::add_value(_w, _v.val(), _parent);
  }
};

}  // namespace rfl::parsing

namespace test_from_generic_ptr_reader {

struct ContainerWithCustoms {
  ExternalGenericOnly ext;
  std::optional<ExternalGenericOnly> opt_ext;
  std::vector<ExternalGenericOnly> vec_ext;
  rfl::Description<"desc", ExternalGenericOnly> desc_ext;
  AgnosticCustom agnostic;
};

DeepNode make_deep(const int depth) {
  DeepNode root{
      .level = depth, .label = "lvl_" + std::to_string(depth), .next = nullptr};
  if (depth > 0) {
    root.next = std::make_unique<DeepNode>(make_deep(depth - 1));
  }
  return root;
}

TEST(generic, ptr_reader_deep_roundtrip_and_generic) {
  const auto orig = make_deep(80);
  const auto g = rfl::to_generic(orig);

  const auto decoded = rfl::from_generic<DeepNode>(g);
  ASSERT_TRUE(decoded.has_value()) << decoded.error().what();
  const DeepNode* cur = &(*decoded);
  for (int d = 80; d >= 0; --d) {
    ASSERT_NE(cur, nullptr);
    EXPECT_EQ(cur->level, d);
    EXPECT_EQ(cur->label, "lvl_" + std::to_string(d));
    cur = cur->next.get();
  }
  EXPECT_EQ(cur, nullptr);

  const auto g_copy = rfl::from_generic<rfl::Generic>(g);
  ASSERT_TRUE(g_copy.has_value()) << g_copy.error().what();
  EXPECT_EQ(*g_copy, g);
}

TEST(generic, ptr_reader_external_custom_parser_backcompat) {
  rfl::Generic::Object obj;
  obj["ext"] = std::string("alpha");
  obj["opt_ext"] = std::string("beta");
  rfl::Generic::Array arr;
  arr.emplace_back(std::string("g1"));
  arr.emplace_back(std::string("g2"));
  obj["vec_ext"] = std::move(arr);
  obj["desc_ext"] = std::string("delta");
  obj["agnostic"] = 7;

  const rfl::Generic root(std::move(obj));

  const auto parsed = rfl::from_generic<ContainerWithCustoms>(root);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->ext.secret(), "ext:alpha");
  ASSERT_TRUE(parsed->opt_ext.has_value());
  EXPECT_EQ(parsed->opt_ext->secret(), "ext:beta");
  ASSERT_EQ(parsed->vec_ext.size(), 2u);
  EXPECT_EQ(parsed->vec_ext[0].secret(), "ext:g1");
  EXPECT_EQ(parsed->vec_ext[1].secret(), "ext:g2");
  EXPECT_EQ(parsed->desc_ext.get().secret(), "ext:delta");
  EXPECT_EQ(parsed->agnostic.val(), 70);

  const rfl::Generic root_ext(std::string("solo"));
  const auto parsed_root = rfl::from_generic<ExternalGenericOnly>(root_ext);
  ASSERT_TRUE(parsed_root.has_value()) << parsed_root.error().what();
  EXPECT_EQ(parsed_root->secret(), "ext:solo");

  // to_generic (FastWriter) also auto-forwards to custom generic::Writer Parser
  const rfl::Generic written = rfl::to_generic(*parsed);
  const auto roundtrip = rfl::from_generic<ContainerWithCustoms>(written);
  ASSERT_TRUE(roundtrip.has_value()) << roundtrip.error().what();
  EXPECT_EQ(roundtrip->ext.secret(), "ext:ext:alpha");
  EXPECT_EQ(roundtrip->agnostic.val(), 700);
}

TEST(generic, ptr_reader_nullptr_safety) {
  const rfl::internal::generic::PtrReader r;
  EXPECT_TRUE(r.is_empty(nullptr));
  EXPECT_FALSE(r.to_basic_type<int>(nullptr).has_value());
  EXPECT_FALSE(r.to_array(nullptr).has_value());
  EXPECT_FALSE(r.to_object(nullptr).has_value());
  EXPECT_FALSE(r.get_field_from_array(0, nullptr).has_value());
  EXPECT_FALSE(r.get_field_from_object("x", nullptr).has_value());
  EXPECT_FALSE(r.use_custom_constructor<int>(nullptr).has_value());

  struct DummyReader {
    std::optional<rfl::Error> read(const rfl::Generic*) const {
      return std::nullopt;
    }
    void read(std::string_view, const rfl::Generic*) const {}
  };
  EXPECT_TRUE(r.read_array(DummyReader{}, nullptr).has_value());
  EXPECT_TRUE(r.read_object(DummyReader{}, nullptr).has_value());

  const auto null_ext =
      rfl::parsing::Parser<rfl::internal::generic::PtrReader,
                           rfl::generic::Writer, ExternalGenericOnly,
                           rfl::Processors<>>::read(r, nullptr);
  EXPECT_FALSE(null_ext.has_value());
}

struct NestedRpc {
  std::variant<int, std::string> id;
  std::map<std::string, std::vector<int>> matrix;
  std::optional<std::string> note;
  rfl::Object<rfl::Generic> dyn;
};

TEST(generic, fastwriter_ptrreader_nested_rpc_roundtrip) {
  NestedRpc orig;
  orig.id = std::string("req-42");
  orig.matrix["a"] = {1, 2, 3};
  orig.matrix["b"] = {4, 5};
  orig.note = "hello";
  orig.dyn["x"] = 100;
  orig.dyn["y"] = true;

  const rfl::Generic g = rfl::to_generic(orig);
  const auto back = rfl::from_generic<NestedRpc>(g);
  ASSERT_TRUE(back.has_value()) << back.error().what();
  EXPECT_EQ(std::get<std::string>(back->id), "req-42");
  EXPECT_EQ(back->matrix, orig.matrix);
  EXPECT_EQ(back->note, orig.note);
  EXPECT_EQ(rfl::to_generic(*back), g);
}

struct DerivedFromIntParser {
  int v = 0;
};

struct ContextAwareCustom {
  bool omit_when_in_object = false;
  int v = 0;
};

}  // namespace test_from_generic_ptr_reader

namespace rfl::parsing {

template <class ProcessorsType>
struct Parser<rfl::generic::Reader, rfl::generic::Writer,
              test_from_generic_ptr_reader::DerivedFromIntParser,
              ProcessorsType>
    : Parser<rfl::generic::Reader, rfl::generic::Writer, int, ProcessorsType> {
  static Result<test_from_generic_ptr_reader::DerivedFromIntParser> read(
      const rfl::generic::Reader& _r,
      const rfl::generic::Reader::InputVarType& _var) noexcept {
    return _r.template to_basic_type<int>(_var).transform([](const int _x) {
      return test_from_generic_ptr_reader::DerivedFromIntParser{_x + 100};
    });
  }

  template <class P>
  static void write(
      const rfl::generic::Writer& _w,
      const test_from_generic_ptr_reader::DerivedFromIntParser& _var,
      const P& _parent) noexcept {
    Parent<rfl::generic::Writer>::add_value(_w, _var.v + 200, _parent);
  }
};

template <class ProcessorsType>
struct Parser<rfl::generic::Reader, rfl::generic::Writer,
              test_from_generic_ptr_reader::ContextAwareCustom,
              ProcessorsType> {
  static Result<test_from_generic_ptr_reader::ContextAwareCustom> read(
      const rfl::generic::Reader& _r,
      const rfl::generic::Reader::InputVarType& _var) noexcept {
    return _r.template to_basic_type<int>(_var).transform([](const int _x) {
      return test_from_generic_ptr_reader::ContextAwareCustom{false, _x};
    });
  }

  template <class P>
  static void write(
      const rfl::generic::Writer& _w,
      const test_from_generic_ptr_reader::ContextAwareCustom& _var,
      const P& _parent) noexcept {
    using W = rfl::generic::Writer;
    using PType = std::remove_cvref_t<P>;
    if constexpr (std::is_same_v<PType, typename Parent<W>::Object>) {
      if (_var.omit_when_in_object) {
        return;
      }
      Parent<W>::add_value(
          _w, std::string(_parent.name_) + "=" + std::to_string(_var.v),
          _parent);
    } else if constexpr (std::is_same_v<PType, typename Parent<W>::Array>) {
      Parent<W>::add_value(_w, _var.v * 10, _parent);
      Parent<W>::add_value(_w, _var.v * 10 + 1, _parent);
    } else {
      Parent<W>::add_value(_w, _var.v, _parent);
    }
  }
};

}  // namespace rfl::parsing

namespace test_from_generic_ptr_reader {

struct HolderWithDerivedAndContext {
  DerivedFromIntParser derived;
  ContextAwareCustom kept;
  ContextAwareCustom omitted;
  std::vector<ContextAwareCustom> items;
};

TEST(generic, derived_parser_and_parent_context_preserved) {
  rfl::Generic::Object in;
  in["derived"] = 7;
  in["kept"] = 5;
  in["omitted"] = 9;
  rfl::Generic::Array arr;
  arr.emplace_back(2);
  in["items"] = std::move(arr);

  const auto parsed = rfl::from_generic<HolderWithDerivedAndContext>(
      rfl::Generic(std::move(in)));
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->derived.v, 107);
  EXPECT_EQ(parsed->kept.v, 5);
  EXPECT_EQ(parsed->omitted.v, 9);

  HolderWithDerivedAndContext out = *parsed;
  out.omitted.omit_when_in_object = true;
  const rfl::Generic g = rfl::to_generic(out);
  const auto obj = g.to_object();
  ASSERT_TRUE(obj.has_value());
  EXPECT_EQ(obj->at("derived").to_int().value(), 307);
  EXPECT_EQ(obj->at("kept").to_string().value(), "kept=5");
  EXPECT_EQ(obj->count("omitted"), 0u);
  const auto items_arr = obj->at("items").to_array();
  ASSERT_TRUE(items_arr.has_value());
  ASSERT_EQ(items_arr->size(), 2u);
  EXPECT_EQ((*items_arr)[0].to_int().value(), 20);
  EXPECT_EQ((*items_arr)[1].to_int().value(), 21);
}

}  // namespace test_from_generic_ptr_reader
