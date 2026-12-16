#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/internal/DirectFieldNames.hpp>
#include <string>
#include <string_view>

namespace test_direct_field_names {

struct Basic {
  int first_value = 0;
  std::string second_name;
  rfl::Rename<"customKey", int> third_field{0};
};

struct FlattenedInner {
  int inner_a = 0;
  rfl::Rename<"innerRenamed", int> inner_b{0};
};

struct FlattenedOuter {
  int top_field = 0;
  rfl::Flatten<FlattenedInner> flat;
};

struct XmlSpecial {
  int xml_content = 0;
  int regular_field = 0;
};

// Auditor A Finding 1.5: rfl::ExtraFields member name is never serialized as a
// key and must not collide with rfl::Rename or case-transformed fields.
struct ExtraCollide {
  rfl::Rename<"extra", int> a{42};
  rfl::ExtraFields<int> extra;
};

struct SnakeCollide {
  int extraFields = 7;
  rfl::ExtraFields<int> extra_fields;
};

struct WideExtraCollide {
  int f0 = 0;
  int f1 = 1;
  int f2 = 2;
  int f3 = 3;
  int f4 = 4;
  int f5 = 5;
  int f6 = 6;
  int f7 = 7;
  rfl::Rename<"extra", int> f8{8};
  rfl::ExtraFields<int> extra;
};

struct FlatSubExtra {
  rfl::ExtraFields<int> extra;
};

struct FlatExtraCollide {
  rfl::Rename<"extra", int> a{1};
  rfl::Flatten<FlatSubExtra> sub;
};

TEST(generic, direct_field_names_basic_flatten_and_case_transforms) {
  using Base = rfl::internal::DirectFieldNames<Basic>;
  ASSERT_EQ(Base::size_, 3u);
  EXPECT_EQ(Base::names_[0], "first_value");
  EXPECT_EQ(Base::names_[1], "second_name");
  EXPECT_EQ(Base::names_[2], "customKey");

  using Camel = rfl::internal::DirectFieldNames<
      Basic, rfl::internal::direct_case_pipeline_t<
                 rfl::Processors<rfl::SnakeCaseToCamelCase>>>;
  EXPECT_EQ(Camel::names_[0], "firstValue");
  EXPECT_EQ(Camel::names_[1], "secondName");
  EXPECT_EQ(Camel::names_[2], "customKey");

  using Flat = rfl::internal::DirectFieldNames<
      FlattenedOuter, rfl::internal::direct_case_pipeline_t<
                          rfl::Processors<rfl::SnakeCaseToPascalCase>>>;
  ASSERT_EQ(Flat::size_, 3u);
  EXPECT_EQ(Flat::names_[0], "TopField");
  EXPECT_EQ(Flat::names_[1], "InnerA");
  EXPECT_EQ(Flat::names_[2], "innerRenamed");

  using Xml = rfl::internal::DirectFieldNames<
      XmlSpecial, rfl::internal::direct_case_pipeline_t<
                      rfl::Processors<rfl::SnakeCaseToCamelCase>>>;
  EXPECT_EQ(Xml::names_[0], "xml_content");
  EXPECT_EQ(Xml::names_[1], "regularField");
}

TEST(generic, direct_field_names_extra_fields_no_collision) {
  using E1 = rfl::internal::DirectFieldNames<ExtraCollide>;
  ASSERT_EQ(E1::size_, 2u);
  EXPECT_EQ(E1::names_[0], "extra");

  using E2 = rfl::internal::DirectFieldNames<
      SnakeCollide, rfl::internal::direct_case_pipeline_t<
                        rfl::Processors<rfl::CamelCaseToSnakeCase>>>;
  ASSERT_EQ(E2::size_, 2u);
  EXPECT_EQ(E2::names_[0], "extra_fields");

  using E3 = rfl::internal::DirectFieldNames<WideExtraCollide>;
  ASSERT_EQ(E3::size_, 10u);
  EXPECT_EQ(E3::names_[8], "extra");

  using E4 = rfl::internal::DirectFieldNames<FlatExtraCollide>;
  ASSERT_EQ(E4::size_, 2u);
  EXPECT_EQ(E4::names_[0], "extra");
}

template <class A, class B>
struct OperatorLocalPair {
  A first{};
  B second{};
};

struct OperatorLocalHost {
  template <class Local>
  static void check_local() {
    using DirectLocal = rfl::internal::DirectFieldNames<Local>;
    static_assert(DirectLocal::size_ == 2u);
    static_assert(DirectLocal::names_[0] == "alpha");
    static_assert(DirectLocal::names_[1] == "beta");
    EXPECT_EQ(DirectLocal::names_[0], "alpha");
    EXPECT_EQ(DirectLocal::names_[1], "beta");

    using DirectPair =
        rfl::internal::DirectFieldNames<OperatorLocalPair<Local, int>>;
    static_assert(DirectPair::size_ == 2u);
    static_assert(DirectPair::names_[0] == "first");
    static_assert(DirectPair::names_[1] == "second");
    EXPECT_EQ(DirectPair::names_[0], "first");
    EXPECT_EQ(DirectPair::names_[1], "second");
  }

  void operator<(int) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
  void operator<=(int) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
  void operator<<(int) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
  void operator<<=(int) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
  void operator>(int) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
  void operator>=(int) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
  void operator>>(int) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
  void operator>>=(int) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
  void operator<=>(int) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
  const OperatorLocalHost* operator->() const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
    return this;
  }
  void operator->*(int) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
  void operator,(int) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
  template <class T>
  void operator<(T) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
  template <class T>
  void operator>(T) const {
    struct Local {
      int alpha = 0;
      int beta = 0;
    };
    check_local<Local>();
  }
};

TEST(generic, direct_field_names_local_structs_in_operators) {
  const OperatorLocalHost h{};
  h < 1;
  h <= 1;
  h << 1;
  h <<= 1;
  h > 1;
  h >= 1;
  h >> 1;
  h >>= 1;
  (void)(h <=> 1);
  (void)h.operator->();
  h->*1;
  (h, 1);
  h.operator< <double>(1.0);
  h.operator><double>(1.0);
}

}  // namespace test_direct_field_names
