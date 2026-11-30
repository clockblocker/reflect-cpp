#ifndef RFL_INTERNAL_CPP20_NUM_FIELDS_HPP_
#define RFL_INTERNAL_CPP20_NUM_FIELDS_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

/*
We infer the number of fields using by figuring out how many fields
we need to construct it. This is done by implementing the constructible
concept, see below.

However, there is a problem with C arrays. Suppose you have a struct
like this:

struct A{
    int arr[3];
};

Then, the struct can be initialized like this:

const auto a = A{1, 2, 3};

This is a problem, because a naive logic would believe that A
has three fields, when in fact it has only one.

That is why we use the constructible concept to get the maximum
possible number of fields and then try to subdivide them into arrays
in order to figure out which of these fields is in fact an array.

Basically, for every field there is, we try to squeeze as many variables into
the potential array as we can without missing variables in subsequent fields.
This is the purpose of get_nested_array_size().
*/

#include <cstddef>
#include <type_traits>
#include <utility>

#if __GNUC__
#ifndef __clang__
#pragma GCC system_header
#endif
#endif

#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wundefined-var-template"
#pragma clang diagnostic ignored "-Wundefined-inline"
#endif

namespace rfl::internal::cpp20 {

#if defined(REFLECT_CPP_C_ARRAYS_OR_INHERITANCE) || \
    defined(REFLECTCPP_C_ARRAYS_OR_INHERITANCE)
template <class Derived>
struct any_empty_base {
  any_empty_base(std::size_t);
  template <class Base>
    requires(
        std::is_empty_v<std::remove_cvref_t<Base>> &&
        std::is_base_of_v<std::remove_cvref_t<Base>,
                          std::remove_cv_t<Derived>> &&
        !std::is_same_v<std::remove_cvref_t<Base>, std::remove_cv_t<Derived>>)
  constexpr operator Base&() const noexcept;
};

template <class Derived>
struct any_base {
  any_base(std::size_t);
  template <class Base>
    requires(
        std::is_base_of_v<std::remove_cvref_t<Base>,
                          std::remove_cv_t<Derived>> &&
        !std::is_same_v<std::remove_cvref_t<Base>, std::remove_cv_t<Derived>>)
  constexpr operator Base&() const noexcept;
};
#endif

struct any {
  any(std::size_t);
  template <typename T>
  constexpr operator T() const noexcept;
};

template <typename T>
struct CountFieldsHelper {
  template <std::size_t n>
  static consteval bool constructible() {
    return []<std::size_t... is>(std::index_sequence<is...>) {
      return requires { T{any(is)...}; };
    }(std::make_index_sequence<n>());
  }

  struct ConstructiblePred {
    template <std::size_t n>
    static consteval bool check() {
      return constructible<n>();
    }
  };

  // Invariant: Pred::check<lo>() is true, Pred::check<hi>() is false, lo < hi.
  template <typename Pred, std::size_t lo, std::size_t hi>
  static consteval std::size_t binary_search_max() {
    if constexpr (lo + 1 >= hi) {
      return lo;
    } else {
      constexpr std::size_t mid = lo + (hi - lo) / 2;
      if constexpr (Pred::template check<mid>()) {
        return binary_search_max<Pred, mid, hi>();
      } else {
        return binary_search_max<Pred, lo, mid>();
      }
    }
  }

  template <typename Pred, std::size_t n, std::size_t limit>
  static consteval std::size_t find_valid_pow2() {
    if constexpr (Pred::template check<n>()) {
      return n;
    } else if constexpr (n <= limit / 2) {
      return find_valid_pow2<Pred, n * 2, limit>();
    } else {
      return limit + 1;
    }
  }

  template <typename Pred, std::size_t k, std::size_t max_possible,
            std::size_t pow2_limit>
  static consteval bool check_fallback_candidate() {
    if constexpr (k <= max_possible &&
                  !(k <= pow2_limit && (k & (k - 1)) == 0)) {
      return Pred::template check<k>();
    } else {
      return false;
    }
  }

  // Chunked short-circuiting fallback over [n, max_possible], skipping powers
  // of 2 <= pow2_limit already probed by find_valid_pow2.
  template <typename Pred, std::size_t n, std::size_t max_possible,
            std::size_t pow2_limit>
  static consteval std::size_t find_valid_linear_fallback() {
    if constexpr (n > max_possible) {
      static_assert(n <= max_possible,
                    "Type is not aggregate-constructible; rfl::num_fields "
                    "requires an aggregate type.");
      return 0;
    } else if constexpr (check_fallback_candidate<Pred, n, max_possible,
                                                  pow2_limit>()) {
      return n;
    } else if constexpr (check_fallback_candidate<Pred, n + 1, max_possible,
                                                  pow2_limit>()) {
      return n + 1;
    } else if constexpr (check_fallback_candidate<Pred, n + 2, max_possible,
                                                  pow2_limit>()) {
      return n + 2;
    } else if constexpr (check_fallback_candidate<Pred, n + 3, max_possible,
                                                  pow2_limit>()) {
      return n + 3;
    } else if constexpr (check_fallback_candidate<Pred, n + 4, max_possible,
                                                  pow2_limit>()) {
      return n + 4;
    } else if constexpr (check_fallback_candidate<Pred, n + 5, max_possible,
                                                  pow2_limit>()) {
      return n + 5;
    } else if constexpr (check_fallback_candidate<Pred, n + 6, max_possible,
                                                  pow2_limit>()) {
      return n + 6;
    } else if constexpr (check_fallback_candidate<Pred, n + 7, max_possible,
                                                  pow2_limit>()) {
      return n + 7;
    } else {
      return find_valid_linear_fallback<Pred, n + 8, max_possible,
                                        pow2_limit>();
    }
  }

  // Finds some n in [min_req, max_args] where Pred::check<n>() holds.
  // Probes 0 first (1 probe for default-constructible types), then powers of 2
  // up to min(sizeof(T), 256) to land inside [min_req, max_args] in O(log N)
  // whenever max_args >= 2 * min_req (or either endpoint is a power of 2),
  // falling back to a chunked scan otherwise.
  template <typename Pred>
  static consteval std::size_t find_first_valid() {
    if constexpr (Pred::template check<0>()) {
      return 0;
    } else {
      constexpr std::size_t sizeof_t = static_cast<std::size_t>(sizeof(T));
#if defined(REFLECT_CPP_C_ARRAYS_OR_INHERITANCE) || \
    defined(REFLECTCPP_C_ARRAYS_OR_INHERITANCE)
      // Allow up to 256 args so EBO aggregates with multiple empty bases and
      // non-default fields can exceed sizeof(T).
      constexpr std::size_t max_possible = sizeof_t < 256 ? 256 : sizeof_t;
#else
      // Without C-array/inheritance EBO, bound linear fallback by sizeof(T)
      // to avoid 256-probe compile-fail blowups on small non-aggregates.
      constexpr std::size_t max_possible = sizeof_t;
#endif
      constexpr std::size_t pow2_limit = sizeof_t < 256 ? sizeof_t : 256;
      constexpr std::size_t hit = find_valid_pow2<Pred, 1, pow2_limit>();
      if constexpr (hit <= pow2_limit) {
        return hit;
      } else {
        return find_valid_linear_fallback<Pred, 2, max_possible, pow2_limit>();
      }
    }
  }

  static consteval std::size_t find_first_constructible() {
    return find_first_valid<ConstructiblePred>();
  }

  template <typename Pred, std::size_t lo, std::size_t step = 1>
  static consteval std::size_t expand_and_search() {
    constexpr std::size_t sizeof_t = static_cast<std::size_t>(sizeof(T));
    // Allow at least 256 args so empty base optimization (EBO) and
    // [[no_unique_address]] aggregates with more args than sizeof(T) work.
    // Exponential probing takes O(log max_possible) probes even on variadic
    // non-aggregates.
    constexpr std::size_t max_possible = sizeof_t < 256 ? 256 : sizeof_t;
    static_assert(lo <= max_possible);
    constexpr std::size_t probe =
        (step > max_possible - lo) ? (max_possible + 1) : (lo + step);
    if constexpr (Pred::template check<probe>()) {
      if constexpr (probe <= max_possible) {
        return expand_and_search<Pred, probe, step * 2>();
      } else {
        static_assert(
            probe <= max_possible,
            "Type is constructible with more arguments than the supported "
            "limit; rfl::num_fields requires an aggregate type.");
        return max_possible;
      }
    } else {
      return binary_search_max<Pred, lo, probe>();
    }
  }

#if defined(REFLECT_CPP_C_ARRAYS_OR_INHERITANCE) || \
    defined(REFLECTCPP_C_ARRAYS_OR_INHERITANCE)
  template <std::size_t l, std::size_t nested, std::size_t r>
  static consteval bool constructible_with_nested() {
    return []<std::size_t... i, std::size_t... j, std::size_t... k>(
               std::index_sequence<i...>, std::index_sequence<j...>,
               std::index_sequence<k...>) {
      return requires { T{any(i)..., {any(j)...}, any(k)...}; };
    }(std::make_index_sequence<l>(), std::make_index_sequence<nested>(),
           std::make_index_sequence<r>());
  }

  template <std::size_t n>
  static consteval bool constructible_all_braced_single() {
    return []<std::size_t... is>(std::index_sequence<is...>) {
      return requires { T{{any(is)}...}; };
    }(std::make_index_sequence<n>());
  }

  template <std::size_t n, std::size_t max_arg_num>
  static consteval bool has_n_base_param() {
    constexpr auto right_len = max_arg_num >= n ? max_arg_num - n : 0;
    return []<std::size_t... l, std::size_t... r>(std::index_sequence<l...>,
                                                  std::index_sequence<r...>) {
      return requires { T{any_base<T>(l)..., any(r)...}; };
    }(std::make_index_sequence<n>(), std::make_index_sequence<right_len>());
  }

  template <std::size_t max_args, std::size_t k>
  static consteval bool has_k_leading_empty_bases() {
    return []<std::size_t... l, std::size_t... r>(std::index_sequence<l...>,
                                                  std::index_sequence<r...>) {
      return requires { T{any_empty_base<T>(l)..., any_base<T>(r)...}; };
    }(std::make_index_sequence<k>(), std::make_index_sequence<max_args - k>());
  }

  template <std::size_t max_args, std::size_t index>
  static consteval bool is_sole_non_empty_base() {
    return []<std::size_t... l, std::size_t... r>(std::index_sequence<l...>,
                                                  std::index_sequence<r...>) {
      return requires {
        T{any_empty_base<T>(l)..., any_base<T>(0), any_empty_base<T>(r)...};
      };
    }(std::make_index_sequence<index>(),
           std::make_index_sequence<max_args - index - 1>());
  }

  template <std::size_t arg_index>
  struct NestedBasePred {
    template <std::size_t n>
    static consteval bool check() {
      return constructible_with_nested<arg_index, n, 0>();
    }
  };

  template <std::size_t max_arg_num>
  struct BaseParamPred {
    template <std::size_t n>
    static consteval bool check() {
      return has_n_base_param<n, max_arg_num>();
    }
  };

  template <std::size_t max_args>
  struct EmptyBasePrefixPred {
    template <std::size_t k>
    static consteval bool check() {
      return has_k_leading_empty_bases<max_args, k>();
    }
  };

  template <std::size_t index>
  struct NestedZeroRightPred {
    template <std::size_t r>
    static consteval bool check() {
      return constructible_with_nested<index, 0, r>();
    }
  };

  template <std::size_t index, std::size_t remaining>
  struct NestedZeroWidthPred {
    template <std::size_t k>
    static consteval bool check() {
      return constructible_with_nested<index, 0, remaining - k>();
    }
  };

  // Invariant: Pred::check<lo>() is false, Pred::check<hi>() is true, lo < hi.
  template <typename Pred, std::size_t lo, std::size_t hi>
  static consteval std::size_t binary_search_min() {
    if constexpr (lo + 1 >= hi) {
      return hi;
    } else {
      constexpr std::size_t mid = lo + (hi - lo) / 2;
      if constexpr (Pred::template check<mid>()) {
        return binary_search_min<Pred, lo, mid>();
      } else {
        return binary_search_min<Pred, mid, hi>();
      }
    }
  }

  // Invariant: Pred::check<lo>() is true, and the true maximum is <= max_val.
  template <typename Pred, std::size_t max_val, std::size_t lo,
            std::size_t step = 1>
  static consteval std::size_t expand_and_search_bounded() {
    if constexpr (lo >= max_val) {
      return max_val;
    } else if constexpr (step >= max_val - lo) {
      if constexpr (Pred::template check<max_val>()) {
        return max_val;
      } else {
        return binary_search_max<Pred, lo, max_val>();
      }
    } else {
      constexpr std::size_t probe = lo + step;
      if constexpr (Pred::template check<probe>()) {
        return expand_and_search_bounded<Pred, max_val, probe, step * 2>();
      } else {
        return binary_search_max<Pred, lo, probe>();
      }
    }
  }

  // Invariant: Pred::check<lo>() is false, Pred::check<max_k>() is true,
  // and Pred::check<k>() is monotone non-decreasing on [lo, max_k].
  template <typename Pred, std::size_t lo, std::size_t max_k,
            std::size_t step = 1>
  static consteval std::size_t expand_and_search_min() {
    if constexpr (step >= max_k - lo) {
      return binary_search_min<Pred, lo, max_k>();
    } else {
      constexpr std::size_t probe = lo + step;
      if constexpr (Pred::template check<probe>()) {
        return binary_search_min<Pred, lo, probe>();
      } else {
        return expand_and_search_min<Pred, probe, max_k, step * 2>();
      }
    }
  }

  template <std::size_t first_valid>
  static consteval std::size_t compute_min_constructible_args() {
    if constexpr (first_valid == 0) {
      return 0;
    } else {
      return binary_search_min<ConstructiblePred, 0, first_valid>();
    }
  }

  template <std::size_t first_valid>
  static constexpr std::size_t min_constructible_args_v =
      compute_min_constructible_args<first_valid>();

  // Exact 2-probe certificate that field `index` has flat width `k`:
  // passing `k` nested args and `remaining - k` trailing args succeeds,
  // while passing one more trailing arg fails.
  template <std::size_t index, std::size_t remaining, std::size_t k>
  static consteval bool has_exact_nested_width() {
    if constexpr (k == 0 || k > remaining) {
      return false;
    } else if constexpr (!constructible_with_nested<index, k,
                                                    remaining - k>()) {
      return false;
    } else {
      return !constructible_with_nested<index, k, remaining - k + 1>();
    }
  }

  template <std::size_t index, std::size_t size, std::size_t rest>
  static consteval std::size_t get_nested_array_size_linear() {
    if constexpr (size <= 1) {
      return 1;
    } else if constexpr (constructible_with_nested<index, size, rest>() &&
                         !constructible_with_nested<index, size, rest + 1>()) {
      return size;
    } else {
      return get_nested_array_size_linear<index, size - 1, rest + 1>();
    }
  }

  // Strided search on r = stride, 2*stride, ... < remaining - 1 to land in
  // [R_min, R_max] (width == stride), then binary-search for exact R_max.
  // Returns remaining - R_max (>= 2) if found, or 0 if nested=0 is invalid.
  template <std::size_t index, std::size_t remaining, std::size_t stride,
            std::size_t r = stride>
  static consteval std::size_t find_nested_array_size_strided() {
    if constexpr (r >= remaining - 1) {
      return 0;
    } else if constexpr (constructible_with_nested<index, 0, r>()) {
      constexpr std::size_t hi =
          (stride < remaining - 1 - r) ? (r + stride) : (remaining - 1);
      constexpr std::size_t r_max =
          binary_search_max<NestedZeroRightPred<index>, r, hi>();
      return remaining - r_max;
    } else {
      return find_nested_array_size_strided<index, remaining, stride,
                                            r + stride>();
    }
  }

  template <std::size_t index, std::size_t max, std::size_t first_valid>
  static consteval std::size_t get_nested_array_size() {
    constexpr std::size_t remaining = max - index;
    if constexpr (remaining <= 1) {
      return 1;
    } else if constexpr (constructible_with_nested<index, 1, remaining - 1>()) {
      // Fast path for non-array fields (and 1-element C arrays):
      // by maximality of `max`, any field of flat width k >= 2 leaves at most
      // `remaining - k <= remaining - 2` trailing flat slots, so passing
      // `remaining - 1` trailing args cannot be constructible.
      return 1;
    } else if constexpr (constructible_with_nested<index, 0, remaining - 1>()) {
      // Fast path for empty struct fields (`struct Empty {};`) and other
      // default-constructible non-array fields where `{any(0)}` is ill-formed.
      return 1;
    } else if constexpr (constructible_with_nested<index, 0, 0>()) {
      // Monotone O(log k) path: field `index` is a default-constructible C
      // array of flat width k >= 2 and all trailing fields are
      // default-initializable, so `cwn(index, 0, remaining - k)` is normally
      // monotone non-decreasing in k on [1, remaining]. Verify with the exact
      // 2-probe certificate to guard against non-monotone holes (e.g., a
      // trailing non-default C array with a default member initializer).
      constexpr std::size_t k =
          expand_and_search_min<NestedZeroWidthPred<index, remaining>, 1,
                                remaining, 1>();
      if constexpr (has_exact_nested_width<index, remaining, k>()) {
        return k;
      } else {
        return get_nested_array_size_linear<index, remaining, 0>();
      }
    } else if constexpr (constructible<index + 1>()) {
      // If `T{any(0..index)}` succeeds while `T{any(0..index-1), {}}` failed,
      // field `index` cannot be a C array of width k >= 2 (initializing only
      // element 0 would default-initialize elements 1..k-1, implying `{}` is
      // valid for field `index` and all trailing fields).
      return 1;
    } else {
      // Rare fallback: a non-default-constructible field exists at or after
      // `index`. Any C array at `index` has width k <= min_req - index.
      constexpr std::size_t min_req = min_constructible_args_v<first_valid>;
      constexpr std::size_t max_k =
          (min_req > index) ? (min_req - index) : remaining;
      constexpr std::size_t rest_at_max_k = remaining - max_k;
      if constexpr (max_k <= 1) {
        return 1;
      } else if constexpr (has_exact_nested_width<index, remaining, max_k>()) {
        return max_k;
      } else {
        constexpr std::size_t stride =
            (max >= min_req) ? (max - min_req + 1) : 1;
        if constexpr (stride >= 2) {
          constexpr std::size_t strided =
              find_nested_array_size_strided<index, remaining, stride>();
          if constexpr (has_exact_nested_width<index, remaining, strided>()) {
            return strided;
          } else {
            return get_nested_array_size_linear<index, max_k - 1,
                                                rest_at_max_k + 1>();
          }
        } else {
          return get_nested_array_size_linear<index, max_k - 1,
                                              rest_at_max_k + 1>();
        }
      }
    }
  }

  template <std::size_t max_args>
  static consteval std::size_t find_the_sole_non_empty_base_index() {
    static_assert(max_args >= 1);
    if constexpr (max_args == 1) {
      return 0;
    } else if constexpr (has_k_leading_empty_bases<max_args, max_args>()) {
      // All bases are empty; index 0 has 0 fields.
      return 0;
    } else {
      constexpr std::size_t idx =
          binary_search_max<EmptyBasePrefixPred<max_args>, 0, max_args>();
      static_assert(is_sole_non_empty_base<max_args, idx>());
      return idx;
    }
  }

  template <std::size_t arg_index>
  static consteval std::size_t get_nested_base_field_count() {
    constexpr std::size_t first = find_first_valid<NestedBasePred<arg_index>>();
    return expand_and_search<NestedBasePred<arg_index>, first, 1>();
  }

  template <std::size_t max_arg_num>
  static consteval std::size_t base_param_num() {
    if constexpr (max_arg_num == 0) {
      return 0;
    } else if constexpr (!has_n_base_param<1, max_arg_num>()) {
      return 0;
    } else {
      return expand_and_search_bounded<BaseParamPred<max_arg_num>, max_arg_num,
                                       1, 1>();
    }
  }

  template <std::size_t index, std::size_t max, std::size_t first_valid>
  static consteval std::size_t constructible_no_brace_elision() {
    static_assert(index <= max);
    if constexpr (index == max) {
      return 0;
    } else {
      return 1 + constructible_no_brace_elision<
                     index + get_nested_array_size<index, max, first_valid>(),
                     max, first_valid>();
    }
  }

  template <std::size_t max, std::size_t first_valid>
  static consteval std::size_t count_no_brace_elision_args() {
    if constexpr (max <= 1) {
      return max;
    } else if constexpr (constructible_all_braced_single<max>()) {
      // Every top-level braced clause `{any(i)}` initializes exactly one direct
      // element (no brace elision). Since each direct element has flat width
      // >= 1 and their widths sum to `max`, validity of `max` braced clauses
      // proves all direct elements have width 1 (zero multi-element C arrays).
      return max;
    } else {
      return constructible_no_brace_elision<0, max, first_valid>();
    }
  }
#endif

  static consteval std::size_t count_fields() {
    // Once constructible<first>() holds, exponential + binary search finds the
    // exact maximum in O(log N) SFINAE evaluations instead of O(N).
    constexpr std::size_t first = find_first_constructible();
    constexpr std::size_t max_agg_args =
        expand_and_search<ConstructiblePred, first, 1>();
#if defined(REFLECT_CPP_C_ARRAYS_OR_INHERITANCE) || \
    defined(REFLECTCPP_C_ARRAYS_OR_INHERITANCE)
    constexpr std::size_t no_brace_ellison_args =
        count_no_brace_elision_args<max_agg_args, first>();
    constexpr std::size_t base_args = base_param_num<no_brace_ellison_args>();
    if constexpr (no_brace_ellison_args == 0 && base_args == 0) {
      // Empty struct
      return 0;
    } else if constexpr (base_args == no_brace_ellison_args) {
      // Special case when the derived class is empty.
      // In such cases the filed number is the fields in base class.
      // Note that there should be only one base class in this case.
      return get_nested_base_field_count<
          find_the_sole_non_empty_base_index<max_agg_args>()>();
    } else {
      return no_brace_ellison_args - base_args;
    }
#else
    return max_agg_args;
#endif
  }
};

template <class T>
constexpr std::size_t num_fields = CountFieldsHelper<T>::count_fields();

}  // namespace rfl::internal::cpp20

#ifdef __clang__
#pragma clang diagnostic pop
#endif

#endif
#endif
