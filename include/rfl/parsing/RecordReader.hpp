#ifndef RFL_PARSING_RECORDREADER_HPP_
#define RFL_PARSING_RECORDREADER_HPP_

#include <array>
#include <exception>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>

#include "../internal/no_extra_fields_v.hpp"
#include "../wire.hpp"
#include "FieldErrors.hpp"
#include "Parser_base.hpp"
#include "cold_errors.hpp"
#include "to_single_error_message.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

// Keep dispatch and diagnostics shared across DTOs. Only the storage address,
// conversion and initialization operations depend on a particular member.
template <class R, class P>
struct RecordReader {
  using Input = typename R::InputVarType;
  struct Field {
    using Read = std::optional<Error> (*)(const R&, const Input&, void*,
                                          std::string_view);
    std::string_view name;
    Read convert;
    void (*initialize)(void*);
    bool required;
    bool extra;
  };
  struct State {
    void* target;
    bool seen = false;
    bool written = false;
  };

  const R& reader;
  std::span<const Field> fields;
  std::span<State> state;
  mutable FieldErrors<P> errors{};
  mutable size_t position = 0;
  mutable size_t hint = 0;
  mutable std::unordered_set<std::string> extras{};

  bool stopped() const { return should_stop_on_field_error<P>(errors); }

  // First decoded occurrence wins, even if conversion failed or was skipped.
  // Never send a repeated declared name to the extras collector.
  void read(std::string_view name, const Input& value) const {
    if (stopped()) return;
    if (hint < fields.size() && !fields[hint].extra &&
        fields[hint].name == name) {
      accept(hint, name, value);
      return;
    }
    size_t extra = fields.size();
    for (size_t i = 0; i < fields.size(); ++i) {
      if (fields[i].extra)
        extra = i;
      else if (fields[i].name == name) {
        accept(i, name, value);
        return;
      }
    }
    if (extra != fields.size()) {
      if (extras.emplace(name).second) accept(extra, name, value);
    } else if constexpr (internal::no_extra_fields_v<P>) {
      errors.emplace_back(make_unused_field_error(name));
    }
  }

  void read(int index, const Input& value) const {
    if (stopped()) return;
    if (static_cast<size_t>(index) < fields.size())
      accept(index, fields[index].name, value);
    else if constexpr (internal::no_extra_fields_v<P>)
      errors.emplace_back(make_unused_index_error(index));
  }
  std::optional<Error> read(const Input& value) const {
    if (stopped()) return {};
    if (position >= fields.size()) {
      if (position == fields.size())
        errors.emplace_back(wrap_error(
            "", position, make_stripped_view_too_many_fields_error(position)));
      ++position;
      return {};
    }
    const auto i = position++;
    accept(i, fields[i].name, value);
    return {};
  }

  void accept(size_t i, std::string_view name, const Input& value) const {
    const auto& f = fields[i];
    auto& s = state[i];
    hint = i + 1;
    if (s.seen && !f.extra) return;
    s.seen = true;
    if (!f.convert) return;
    try {
      if (f.extra && !s.written && f.initialize) {
        f.initialize(s.target);
        s.written = true;
      }
      if (auto failure = f.convert(reader, value, s.target, name)) {
        report(i, name, std::move(*failure));
      } else {
        s.written = true;
      }
    } catch (const std::exception& e) {
      report(i, name, Error(e.what()));
    } catch (...) {
      report(i, name, Error("Exception constructing field."));
    }
  }

  void report(size_t i, std::string_view name, Error failure) const {
    if constexpr (internal::no_field_names_v<P>)
      errors.emplace_back(
          wrap_error("Failed to parse field '" + std::string(name) + "': ", i,
                     std::move(failure)));
    else
      errors.emplace_back(wrap_field_error(name, std::move(failure)));
  }

  std::optional<Error> finish() const {
    for (size_t i = 0; i < fields.size() && !stopped(); ++i) {
      const auto& f = fields[i];
      auto& s = state[i];
      if (s.seen && f.convert) continue;
      if (f.required) {
        if constexpr (internal::no_field_names_v<P>)
          errors.emplace_back(make_nested_error(
              i, "Field named '" + std::string(f.name) + "' not found."));
        else
          errors.emplace_back(make_field_not_found_error(f.name));
      } else if (f.initialize) {
        try {
          f.initialize(s.target);
          s.written = true;
        } catch (const std::exception& e) {
          errors.emplace_back(make_field_default_ctor_error(f.name, e.what()));
        } catch (...) {
          errors.emplace_back(
              make_field_default_ctor_error(f.name, "unknown exception."));
        }
      }
    }
    if constexpr (internal::fail_fast_v<P>)
      return std::move(errors).error();
    else if (!errors.empty())
      return to_single_error(std::move(errors));
    return {};
  }
};

template <class R, class P, size_t N>
struct SizedRecord : RecordReader<R, P> {
  static constexpr size_t size() { return N; }
};

// Legacy node formats may require the static width for their physical reads.
// Pull cursors use a single traversal instantiation for every width.
template <bool Positional, class R, class P, size_t N>
std::optional<Error> read_record(
    const R& reader, const typename R::InputVarType& input,
    const std::array<typename RecordReader<R, P>::Field, N>& fields,
    std::array<typename RecordReader<R, P>::State, N>& state) {
  SizedRecord<R, P, N> record{{reader, fields, state}};
  const auto& visitor = [&]() -> const auto& {
    if constexpr (requires { typename R::PullSource; })
      return static_cast<const RecordReader<R, P>&>(record);
    else
      return record;
  }();
  if constexpr (Positional) {
    auto arr = reader.to_array(input);
    if (!arr) return std::move(arr).error();
    if (auto err = reader.read_array(visitor, *arr)) return err;
  } else {
    auto obj = reader.to_object(input);
    if (!obj) return std::move(obj).error();
    if (auto err = reader.read_object(visitor, *obj)) return err;
  }
  return record.finish();
}
}  // namespace rfl::parsing
#endif
