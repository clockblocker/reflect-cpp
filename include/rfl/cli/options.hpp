#ifndef RFL_CLI_OPTIONS_HPP_
#define RFL_CLI_OPTIONS_HPP_

#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "../DefaultVal.hpp"
#include "../Deprecated.hpp"
#include "../Description.hpp"
#include "../NamedTuple.hpp"
#include "../Nullable.hpp"
#include "../Positional.hpp"
#include "../Rename.hpp"
#include "../Short.hpp"
#include "../TriState.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/is_extra_fields.hpp"
#include "../internal/is_named_tuple.hpp"
#include "../internal/is_positional.hpp"
#include "../internal/is_short.hpp"
#include "../internal/processed_t.hpp"
#include "../parsing/is_string_map.hpp"
#include "Parser.hpp"
#include "Reader.hpp"

namespace rfl::cli::internal {

/// What an option does with the token that follows it.
enum class OptionKind {
  /// A boolean field: `--flag` or `-f`. `--flag` never takes the next
  /// token; `-f` takes it only if it is `true`, `false`, `1` or `0`.
  flag,
  /// A field that takes a value: `--key=value`, `-k value` or `-k=value`.
  value,
  /// A known path whose kind cannot be decided from the type (a nested
  /// struct, a map, a variant or rfl::Generic). `--key`
  /// never takes the next token, so alone it passes an empty value. A short
  /// alias `-k` takes the next token unless it looks like an option.
  other,
  /// No field matches this option.
  unknown
};

/// How an option is given on the command line.
struct Option {
  OptionKind kind = OptionKind::unknown;
};

/// The options that a target struct accepts, built from its fields by
/// make_options on every read. parse_argv uses it to decide whether a short
/// option takes the next token as its value, and resolve_args to map short
/// aliases and positional arguments to fields. Names are the field names
/// after processors (kebab-case, rfl::Rename) are applied.
struct Options {
  /// The options of the top-level fields, by name.
  std::map<std::string, Option> long_options;

  /// The short aliases given by rfl::Short (`p` for `-p`), mapped to the path
  /// of their field.
  std::map<std::string, std::string> short_options;

  /// The paths of the rfl::Positional fields, in declaration order, wherever
  /// rfl::Positional sits among a field's wrappers. Each takes one positional
  /// argument.
  std::vector<std::string> positionals;

  /// Whether short options can be grouped (`-qv`, `-fcsv`). make_options
  /// sets it. Without a table (the table-less parse_argv), `-abc` is the
  /// one short option `abc`.
  bool group_short_options = false;

  /// Whether tokens such as `-5` and `-.5` are short options rather than
  /// negative numbers. They are when parse_argv is called without the
  /// struct. make_options clears it unless, as in argparse, a short option's
  /// name looks like a number (`-1`).
  bool negative_numbers_are_options = true;

  /// A short name that two fields give with rfl::Short, such as
  /// `rfl::Short<"o", A> a; rfl::Short<"o", B> b;`, or empty. Reading such a
  /// struct fails.
  std::string duplicate_short_name;

  /// Returns the long option `--_name`.
  Option find_long(const std::string& _name) const {
    const auto it = long_options.find(_name);
    return it == long_options.end() ? Option{} : it->second;
  }

  /// Returns the option that the short alias `-_name` stands for.
  Option find_short(const std::string& _name) const {
    const auto it = short_options.find(_name);
    return it == short_options.end() ? Option{} : find_long(it->second);
  }
};

/// Returns true if the token is one of the values that a bool flag given
/// without '=' takes from the next token: "true", "false", "1" or "0".
/// @param _token The command-line token to check
/// @return true if it is a boolean literal, false otherwise
inline bool is_bool_literal(std::string_view _token) noexcept {
  return _token == "true" || _token == "false" || _token == "1"
         || _token == "0";
}

/// What rfl::Short and rfl::Positional say about a field of type T. They are
/// found through rfl::DefaultVal, std::optional, rfl::Description,
/// rfl::Deprecated and rfl::Rename, in any order. `count` is the number of
/// rfl::Short and rfl::Positional wrappers; a field may have at most one.
template <class T>
struct cli_annotations {
  static constexpr bool is_short = false;
  static constexpr bool is_positional = false;
  static constexpr rfl::internal::StringLiteral<1> short_name = "";
  static constexpr int count = 0;
};

template <class T>
using cli_annotations_t = cli_annotations<std::remove_cvref_t<T>>;

template <class T>
struct cli_annotations<DefaultVal<T>> : cli_annotations_t<T> {};

template <class T>
struct cli_annotations<std::optional<T>> : cli_annotations_t<T> {};

template <class T>
struct cli_annotations<Nullable<T>> : cli_annotations_t<T> {};

template <class T>
struct cli_annotations<TriState<T>> : cli_annotations_t<T> {};

template <rfl::internal::StringLiteral _description, class T>
struct cli_annotations<Description<_description, T>> : cli_annotations_t<T> {};

template <rfl::internal::StringLiteral _deprecation_message,
          rfl::internal::StringLiteral _description, class T>
struct cli_annotations<Deprecated<_deprecation_message, _description, T>>
    : cli_annotations_t<T> {};

template <rfl::internal::StringLiteral _name, class T>
struct cli_annotations<Rename<_name, T>> : cli_annotations_t<T> {};

template <class T>
struct cli_annotations<Positional<T>> : cli_annotations_t<T> {
  static constexpr bool is_short = false;
  static constexpr bool is_positional = true;
  static constexpr int count = cli_annotations_t<T>::count + 1;
};

template <rfl::internal::StringLiteral _name, class T>
struct cli_annotations<Short<_name, T>> : cli_annotations_t<T> {
  static constexpr bool is_short = true;
  static constexpr bool is_positional = false;
  static constexpr auto short_name = _name;
  static constexpr int count = cli_annotations_t<T>::count + 1;
};

/// The CLI metadata of a single NamedTuple field. InnerType is the
/// declared type of the field, whichever wrappers it consists of.
template <class FieldType>
struct field_info {
  using InnerType = typename FieldType::Type;
  using OuterType = std::remove_pointer_t<std::remove_cvref_t<InnerType>>;
  using Annotations = cli_annotations_t<OuterType>;

  static constexpr bool is_positional = Annotations::is_positional;
  static constexpr bool is_short = Annotations::is_short;

  static_assert(Annotations::count <= 1,
                "A field can have only one rfl::Short or rfl::Positional, "
                "wherever it sits among the field's other wrappers.");

  static constexpr std::string_view name() { return FieldType::name(); }
};

/// Strips everything that does not change how a field is written on the
/// command line: optionals, pointers, rfl::Short, rfl::Positional,
/// rfl::Rename, rfl::DefaultVal, rfl::Skip, types with a
/// ReflectionType (rfl::Validator, rfl::Description, rfl::Literal, ...),
/// reflectors and custom parsers.
template <class T, class ProcessorsType>
auto unwrap_option_type() {
  using U = std::remove_cvref_t<T>;
  if constexpr (std::is_pointer_v<U>) {
    return unwrap_option_type<std::remove_pointer_t<U>, ProcessorsType>();
  }
  else if constexpr (parsing::is_optional_v<U> ||
                     rfl::internal::is_nullable_wrapper_v<U> ||
                     rfl::internal::is_tri_state_v<U>) {
    return unwrap_option_type<typename U::value_type, ProcessorsType>();
  }
  else if constexpr (parsing::is_unique_ptr_v<U>
                     || parsing::is_shared_ptr_v<U>) {
    return unwrap_option_type<typename U::element_type, ProcessorsType>();
  }
  else if constexpr (parsing::is_box_v<U>) {
    return unwrap_option_type<
        typename parsing::is_box<U>::element_type, ProcessorsType>();
  }
  else if constexpr (parsing::is_ref_v<U>) {
    return unwrap_option_type<
        typename parsing::is_ref<U>::element_type, ProcessorsType>();
  }
  else if constexpr (rfl::internal::is_short_v<U>
                     || rfl::internal::is_positional_v<U>
                     || parsing::is_rename_v<U>
                     || parsing::is_default_val_v<U>
                     || parsing::is_skip_v<U>) {
    return unwrap_option_type<typename U::Type, ProcessorsType>();
  }
  else if constexpr (rfl::internal::has_read_reflector<U>) {
    return unwrap_option_type<
        typename Reflector<U>::ReflType, ProcessorsType>();
  }
  else if constexpr (rfl::internal::has_reflection_type_v<U>) {
    return unwrap_option_type<typename U::ReflectionType, ProcessorsType>();
  }
  else if constexpr (requires {
                       typename Parser<U, ProcessorsType>::
                           CustomParserHelperStruct;
                     }) {
    return unwrap_option_type<
        typename Parser<U, ProcessorsType>::CustomParserHelperStruct,
        ProcessorsType>();
  }
  else {
    return std::type_identity<U>{};
  }
}

template <class T, class ProcessorsType>
using unwrapped_option_t =
    typename decltype(unwrap_option_type<T, ProcessorsType>())::type;

/// Whether the reader treats T as a struct whose fields are addressed as
/// `--field.sub-field`.
template <class T>
constexpr bool is_option_struct_v =
    (std::is_class_v<T> && std::is_aggregate_v<T> && !parsing::is_array_v<T>
     && !parsing::is_rfl_array_v<T>)
    || rfl::internal::is_named_tuple_v<T>;

/// Whether an option for T may or may not need a value, depending on what
/// it holds: a variant or rfl::Generic can be a bool or a struct. Such an
/// option never takes the next token.
template <class T>
constexpr bool is_open_option_v =
    parsing::is_variant_v<T> || parsing::is_rfl_variant_v<T>
    || parsing::is_tagged_union_v<T>;

/// The NamedTuple whose fields are the options of the struct T: T itself if
/// it is an rfl::NamedTuple (whose names the processors leave alone), or T
/// with the processors applied.
template <class T, class ProcessorsType>
using option_fields_t = typename std::conditional_t<
    rfl::internal::is_named_tuple_v<T>, std::type_identity<T>,
    rfl::internal::Processed<T, ProcessorsType>>::type;

/// Compile-time metadata for one top-level field of a target struct.
struct OptionFieldDescriptor {
  std::string_view name;
  std::string_view short_name;
  OptionKind kind = OptionKind::unknown;
  bool has_long_option = false;
  bool is_short = false;
  bool is_positional = false;
};

/// Returns the OptionKind of a field type T after unwrapping CLI wrappers.
template <class T, class ProcessorsType>
constexpr OptionKind option_kind_for_type() {
  using U = unwrapped_option_t<T, ProcessorsType>;
  if constexpr (std::is_same_v<U, bool>) {
    return OptionKind::flag;
  } else if constexpr (is_open_option_v<U> || parsing::is_string_map_v<U>
                       || is_option_struct_v<U>) {
    return OptionKind::other;
  } else {
    return OptionKind::value;
  }
}

/// Builds the compile-time option descriptor for a single field.
/// Parameterized only on (FieldType, ProcessorsType) — never the enclosing
/// NamedTuple or struct type — so template instantiations stay O(F).
template <class FieldType, class ProcessorsType>
constexpr OptionFieldDescriptor make_option_field_descriptor() {
  using T = std::remove_cvref_t<typename FieldType::Type>;
  using Info = field_info<FieldType>;
  OptionFieldDescriptor desc{};
  desc.name = Info::name();
  desc.is_short = Info::is_short;
  desc.is_positional = Info::is_positional;
  if constexpr (!rfl::internal::is_extra_fields_v<T>) {
    desc.has_long_option = true;
    desc.kind = option_kind_for_type<T, ProcessorsType>();
  }
  if constexpr (Info::is_short) {
    desc.short_name = Info::Annotations::short_name.string_view();
  }
  return desc;
}

template <class ProcessorsType, class... FieldTypes>
constexpr std::array<OptionFieldDescriptor, sizeof...(FieldTypes)>
make_option_descriptors(const NamedTuple<FieldTypes...>*) {
  return std::array<OptionFieldDescriptor, sizeof...(FieldTypes)>{{
      make_option_field_descriptor<std::remove_cvref_t<FieldTypes>,
                                   ProcessorsType>()...}};
}

/// Populates Options from a flat table of compile-time field descriptors.
/// Two fields with the same short name are kept as an error
/// (Options::duplicate_short_name).
inline void populate_options(const OptionFieldDescriptor* _descriptors,
                             const size_t _count, Options* _options) {
  for (size_t i = 0; i < _count; ++i) {
    const auto& desc = _descriptors[i];
    if (desc.has_long_option) {
      _options->long_options[std::string(desc.name)] = Option{desc.kind};
    }
    if (desc.is_short) {
      const auto short_name = std::string(desc.short_name);
      if (!_options->short_options
               .emplace(short_name, std::string(desc.name))
               .second
          && _options->duplicate_short_name.empty()) {
        _options->duplicate_short_name = short_name;
      }
      if (!short_name.empty()
          && ((short_name[0] >= '0' && short_name[0] <= '9')
              || short_name[0] == '.')) {
        _options->negative_numbers_are_options = true;
      }
    }
    if (desc.is_positional) {
      _options->positionals.emplace_back(desc.name);
    }
  }
}

/// Adds the options, short aliases, and positional slots of the top-level
/// fields of T.
template <class T, class ProcessorsType>
void collect_options(Options* _options) {
  using NT = option_fields_t<T, ProcessorsType>;
  if constexpr (NT::size() > 0) {
    static constexpr auto descriptors = make_option_descriptors<ProcessorsType>(
        static_cast<const NT*>(nullptr));
    populate_options(descriptors.data(), descriptors.size(), _options);
  }
}

/// Derives the options that T accepts from its fields: the option of every
/// top-level field, with whether it is a flag or takes a value, and the
/// rfl::Short aliases and rfl::Positional fields.
/// @tparam T The target struct type
/// @tparam ProcessorsType The processors applied to the struct
/// @return The options
template <class T, class ProcessorsType>
Options make_options() {
  Options options;
  options.group_short_options = true;
  // As in argparse, -5 is a negative number unless a short option's name
  // looks like a number (-1).
  options.negative_numbers_are_options = false;
  using U = unwrapped_option_t<T, ProcessorsType>;
  if constexpr (is_option_struct_v<U>) {
    collect_options<U, ProcessorsType>(&options);
  }
  return options;
}

}  // namespace rfl::cli::internal

#endif
