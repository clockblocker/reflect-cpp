/*

MIT License

Copyright (c) 2023-2024 Code17 GmbH

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

*/

#include "rfl/parsing/cold_errors.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "rfl/internal/strings/strings.hpp"
#include "rfl/parsing/to_single_error_message.hpp"
#include "rfl/parsing/wrap_error.hpp"

namespace rfl::internal {

struct Error::Storage {
  enum class WrapKind : std::uint8_t {
    FieldName = 0,
    PrefixAndSeg = 1,
    PrefixOnly = 2,
  };

  struct Explicit {
    std::vector<ErrorDetail> details;
  };

  struct Wrap {
    WrapKind kind = WrapKind::PrefixOnly;
    std::string text;
    std::optional<ErrorDetail::PathSegment> segment;
    Error child;
  };

  struct Multi {
    std::vector<Error> children;
  };

  std::variant<Explicit, Wrap, Multi> payload;
  mutable std::atomic<std::string*> cached_what{nullptr};
  Storage* next_free = nullptr;

  ~Storage() noexcept {
    delete cached_what.load(std::memory_order_relaxed);
  }
};

}  // namespace rfl::internal

namespace rfl::parsing {

class ErrorTreeAccess {
 public:
  using Storage = internal::Error::Storage;
  using StoragePtr = internal::Error::StoragePtr;
  using WrapKind = Storage::WrapKind;

  static Error make_with_storage(StoragePtr&& s) noexcept {
    return Error(std::move(s));
  }
  static const Storage* storage_of(const Error& e) noexcept {
    return e.storage_.get();
  }
  static Storage* release_storage(Error& e) noexcept {
    return e.storage_.release();
  }
  static StoragePtr& storage_slot(Error& e) noexcept { return e.storage_; }
  static const std::string& raw_what(const Error& e) noexcept {
    return e.what_;
  }

  RFL_COLD static void append_indented(std::string& out,
                                       const std::string_view sv,
                                       const std::size_t indent) {
    if (indent == 0U || sv.find('\n') == std::string_view::npos) {
      out.append(sv);
      return;
    }
    const std::size_t spaces = indent * 4U;
    std::size_t pos = 0U;
    while (pos < sv.size()) {
      const std::size_t nl = sv.find('\n', pos);
      if (nl == std::string_view::npos) {
        out.append(sv.substr(pos));
        break;
      }
      out.append(sv.substr(pos, nl - pos + 1U));
      out.append(spaces, ' ');
      pos = nl + 1U;
    }
  }

  RFL_COLD static void append_multi_error_trailer(std::string& out,
                                                  const std::size_t err_limit,
                                                  const std::size_t indent) {
    const std::size_t spaces = indent * 4U;
    out.push_back('\n');
    if (spaces != 0U) out.append(spaces, ' ');
    out.append("...");
    out.push_back('\n');
    if (spaces != 0U) out.append(spaces, ' ');
    out.append("More than ");
    out.append(std::to_string(err_limit));
    out.append(" errors occurred, but I am only showing the first ");
    out.append(std::to_string(err_limit));
    out.push_back('.');
  }

  RFL_COLD static void format_what_into(const Error& root, std::string& out) {
    struct Frame {
      const Error* err;
      std::size_t indent;
      std::size_t next_child;
      std::size_t shown;
    };
    std::vector<Frame> stack;
    stack.push_back({&root, 0U, 0U, 0U});
    while (!stack.empty()) {
      if (stack.back().next_child > 0U) {
        auto& f = stack.back();
        const auto& kids =
            std::get<Storage::Multi>(storage_of(*f.err)->payload).children;
        if (f.next_child < f.shown) {
          const std::size_t spaces = f.indent * 4U;
          out.push_back('\n');
          if (spaces != 0U) out.append(spaces, ' ');
          out.append(std::to_string(f.next_child + 1U));
          out.append(") ");
          const Error* kid = &kids[f.next_child++];
          const std::size_t child_indent = f.indent + 1U;
          stack.push_back({kid, child_indent, 0U, 0U});
          continue;
        }
        if (kids.size() > kDefaultMultiErrorLimit) {
          append_multi_error_trailer(out, kDefaultMultiErrorLimit, f.indent);
        }
        stack.pop_back();
        continue;
      }

      const Error* cur = stack.back().err;
      const std::size_t indent = stack.back().indent;
      for (;;) {
        const Storage* st = storage_of(*cur);
        if (!st || std::holds_alternative<Storage::Explicit>(st->payload)) {
          append_indented(out, raw_what(*cur), indent);
          stack.pop_back();
          break;
        }
        if (const auto* w = std::get_if<Storage::Wrap>(&st->payload)) {
          if (w->kind == WrapKind::FieldName) {
            out.append("Failed to parse field '");
            append_indented(out, w->text, indent);
            out.append("': ");
          } else {
            append_indented(out, w->text, indent);
          }
          cur = &w->child;
          continue;
        }
        const auto& kids = std::get<Storage::Multi>(st->payload).children;
        out.append("Found ");
        out.append(std::to_string(kids.size()));
        out.append(" errors:");
        const std::size_t shown = kids.size() < kDefaultMultiErrorLimit
                                      ? kids.size()
                                      : kDefaultMultiErrorLimit;
        stack.back() = {cur, indent, 1U, shown};
        if (shown > 0U) {
          const std::size_t spaces = indent * 4U;
          out.push_back('\n');
          if (spaces != 0U) out.append(spaces, ' ');
          out.append("1) ");
          stack.push_back({&kids[0], indent + 1U, 0U, 0U});
        }
        break;
      }
    }
  }

  RFL_COLD static void collect_details_into(const Error& root,
                                            std::vector<ErrorDetail>& out) {
    struct Frame {
      const Error* err;
      std::size_t saved_path_len;
      std::string pending_prefix;
      std::size_t next_child;
    };
    std::vector<ErrorDetail::PathSegment> cur_path;
    std::vector<Frame> stack;
    stack.push_back({&root, 0U, {}, 0U});
    while (!stack.empty()) {
      if (stack.back().next_child > 0U) {
        auto& f = stack.back();
        const auto& kids =
            std::get<Storage::Multi>(storage_of(*f.err)->payload).children;
        if (f.next_child < kids.size()) {
          const Error* kid = &kids[f.next_child++];
          std::string pfx = f.pending_prefix;
          const std::size_t plen = cur_path.size();
          stack.push_back({kid, plen, std::move(pfx), 0U});
          continue;
        }
        cur_path.resize(f.saved_path_len);
        stack.pop_back();
        continue;
      }

      const Error* cur = stack.back().err;
      const std::size_t saved_path_len = stack.back().saved_path_len;
      std::string local_prefix = std::move(stack.back().pending_prefix);
      for (;;) {
        const Storage* st = storage_of(*cur);
        if (!st) {
          ErrorDetail d;
          d.path = cur_path;
          if (local_prefix.empty()) {
            d.message = raw_what(*cur);
          } else {
            d.message.reserve(local_prefix.size() + raw_what(*cur).size());
            d.message.append(local_prefix);
            d.message.append(raw_what(*cur));
          }
          out.emplace_back(std::move(d));
          cur_path.resize(saved_path_len);
          stack.pop_back();
          break;
        }
        if (const auto* ex = std::get_if<Storage::Explicit>(&st->payload)) {
          for (const auto& ed : ex->details) {
            ErrorDetail d;
            d.path.reserve(cur_path.size() + ed.path.size());
            d.path.insert(d.path.end(), cur_path.begin(), cur_path.end());
            d.path.insert(d.path.end(), ed.path.begin(), ed.path.end());
            if (ed.path.empty() && !local_prefix.empty()) {
              d.message.reserve(local_prefix.size() + ed.message.size());
              d.message.append(local_prefix);
              d.message.append(ed.message);
            } else {
              d.message = ed.message;
            }
            out.emplace_back(std::move(d));
          }
          cur_path.resize(saved_path_len);
          stack.pop_back();
          break;
        }
        if (const auto* w = std::get_if<Storage::Wrap>(&st->payload)) {
          if (w->kind == WrapKind::FieldName) {
            cur_path.emplace_back(w->text);
            local_prefix.clear();
          } else if (w->kind == WrapKind::PrefixAndSeg) {
            cur_path.push_back(*w->segment);
            local_prefix.clear();
          } else {
            local_prefix.append(w->text);
          }
          cur = &w->child;
          continue;
        }
        const auto& kids = std::get<Storage::Multi>(st->payload).children;
        if (kids.empty()) {
          cur_path.resize(saved_path_len);
          stack.pop_back();
          break;
        }
        const std::size_t child_saved = cur_path.size();
        stack.back() = {cur, saved_path_len, local_prefix, 1U};
        stack.push_back({&kids[0], child_saved, std::move(local_prefix), 0U});
        break;
      }
    }
  }

  RFL_COLD static StoragePtr clone_storage(const StoragePtr& src) {
    if (!src) return nullptr;
    StoragePtr head;
    struct CopyTask {
      const Storage* src;
      StoragePtr* dst;
    };
    std::vector<CopyTask> stack;
    stack.push_back({src.get(), &head});
    while (!stack.empty()) {
      const auto [cur, dst_slot] = stack.back();
      stack.pop_back();
      StoragePtr node(new Storage());
      Storage* raw = node.get();
      *dst_slot = std::move(node);
      if (const auto* ex = std::get_if<Storage::Explicit>(&cur->payload)) {
        raw->payload.emplace<Storage::Explicit>(*ex);
      } else if (const auto* w = std::get_if<Storage::Wrap>(&cur->payload)) {
        auto& dst_w = raw->payload.emplace<Storage::Wrap>(Storage::Wrap{
            w->kind, w->text, w->segment, Error(raw_what(w->child))});
        if (const Storage* c = storage_of(w->child)) {
          stack.push_back({c, &storage_slot(dst_w.child)});
        }
      } else {
        const auto& src_m = std::get<Storage::Multi>(cur->payload);
        auto& dst_m = raw->payload.emplace<Storage::Multi>();
        dst_m.children.reserve(src_m.children.size());
        for (const auto& kid : src_m.children) {
          dst_m.children.emplace_back(raw_what(kid));
        }
        for (std::size_t i = src_m.children.size(); i > 0U; --i) {
          if (const Storage* c = storage_of(src_m.children[i - 1U])) {
            stack.push_back({c, &storage_slot(dst_m.children[i - 1U])});
          }
        }
      }
    }
    return head;
  }

  RFL_COLD static void destroy_storage(Storage* root) noexcept {
    Storage* head = root;
    while (head) {
      Storage* cur = head;
      head = cur->next_free;
      cur->next_free = nullptr;
      if (auto* w = std::get_if<Storage::Wrap>(&cur->payload)) {
        if (Storage* c = release_storage(w->child)) {
          c->next_free = head;
          head = c;
        }
      } else if (auto* m = std::get_if<Storage::Multi>(&cur->payload)) {
        for (auto& kid : m->children) {
          if (Storage* c = release_storage(kid)) {
            c->next_free = head;
            head = c;
          }
        }
      }
      delete cur;
    }
  }
};

}  // namespace rfl::parsing

namespace rfl::internal {

Error::Error(std::string _what, std::vector<ErrorDetail> _details)
    : what_(std::move(_what)) {
  if (!_details.empty()) {
    StoragePtr st(new Storage());
    st->payload.emplace<Storage::Explicit>(
        Storage::Explicit{std::move(_details)});
    storage_ = std::move(st);
  }
}

RFL_COLD void Error::StorageDelete::operator()(Storage* _ptr) const noexcept {
  ::rfl::parsing::ErrorTreeAccess::destroy_storage(_ptr);
}

RFL_COLD Error::StoragePtr Error::copy_storage(const StoragePtr& _ptr) {
  return ::rfl::parsing::ErrorTreeAccess::clone_storage(_ptr);
}

RFL_COLD const std::string& Error::materialize_what_const() const {
  if (!storage_ || std::holds_alternative<Storage::Explicit>(storage_->payload)) {
    return what_;
  }
  if (const std::string* p =
          storage_->cached_what.load(std::memory_order_acquire)) {
    return *p;
  }
  std::unique_ptr<std::string> fresh(new std::string());
  ::rfl::parsing::ErrorTreeAccess::format_what_into(*this, *fresh);
  std::string* expected = nullptr;
  if (storage_->cached_what.compare_exchange_strong(
          expected, fresh.get(), std::memory_order_acq_rel,
          std::memory_order_acquire)) {
    return *fresh.release();
  }
  return *expected;
}

RFL_COLD std::string Error::materialize_what_move() {
  if (!storage_ || std::holds_alternative<Storage::Explicit>(storage_->payload)) {
    return std::move(what_);
  }
  if (std::string* p = storage_->cached_what.exchange(
          nullptr, std::memory_order_acq_rel)) {
    std::string out = std::move(*p);
    delete p;
    return out;
  }
  std::string out;
  ::rfl::parsing::ErrorTreeAccess::format_what_into(*this, out);
  return out;
}

RFL_COLD std::vector<ErrorDetail> Error::materialize_details_const() const {
  if (!storage_) {
    return {ErrorDetail{.path = {}, .message = what_}};
  }
  if (const auto* ex = std::get_if<Storage::Explicit>(&storage_->payload)) {
    return ex->details;
  }
  std::vector<ErrorDetail> out;
  ::rfl::parsing::ErrorTreeAccess::collect_details_into(*this, out);
  return out;
}

RFL_COLD std::vector<ErrorDetail> Error::materialize_details_move() {
  if (!storage_) {
    return {ErrorDetail{.path = {}, .message = std::move(what_)}};
  }
  if (auto* ex = std::get_if<Storage::Explicit>(&storage_->payload)) {
    return std::move(ex->details);
  }
  return materialize_details_const();
}

}  // namespace rfl::internal

namespace rfl::parsing {

Error wrap_error(const std::string_view _prefix,
                 const ErrorDetail::PathSegment& _segment, Error&& _err) {
  ErrorTreeAccess::StoragePtr st(new ErrorTreeAccess::Storage());
  st->payload.emplace<ErrorTreeAccess::Storage::Wrap>(
      ErrorTreeAccess::Storage::Wrap{
          ErrorTreeAccess::WrapKind::PrefixAndSeg,
          std::string(_prefix.data(), _prefix.size()), _segment,
          std::move(_err)});
  return ErrorTreeAccess::make_with_storage(std::move(st));
}

Error wrap_field_error(const std::string_view _name, Error&& _err) {
  ErrorTreeAccess::StoragePtr st(new ErrorTreeAccess::Storage());
  st->payload.emplace<ErrorTreeAccess::Storage::Wrap>(
      ErrorTreeAccess::Storage::Wrap{ErrorTreeAccess::WrapKind::FieldName,
                                     std::string(_name.data(), _name.size()),
                                     std::nullopt, std::move(_err)});
  return ErrorTreeAccess::make_with_storage(std::move(st));
}

Error wrap_error(const std::string_view _prefix, Error&& _err) {
  ErrorTreeAccess::StoragePtr st(new ErrorTreeAccess::Storage());
  st->payload.emplace<ErrorTreeAccess::Storage::Wrap>(
      ErrorTreeAccess::Storage::Wrap{
          ErrorTreeAccess::WrapKind::PrefixOnly,
          std::string(_prefix.data(), _prefix.size()), std::nullopt,
          std::move(_err)});
  return ErrorTreeAccess::make_with_storage(std::move(st));
}

Error make_nested_error(const ErrorDetail::PathSegment& _segment,
                        std::string _msg) {
  auto details = std::vector<ErrorDetail>(
      {ErrorDetail{.path = {_segment}, .message = _msg}});
  return Error(std::move(_msg), std::move(details));
}

std::string to_single_error_message(std::vector<std::string> _errors,
                                    std::optional<std::string> _msg_prefix,
                                    const std::size_t _err_limit) {
  if (_errors.size() == 1) {
    return std::move(_errors[0]);
  }
  std::string out = _msg_prefix
                        ? std::move(*_msg_prefix)
                        : "Found " + std::to_string(_errors.size()) + " errors:";
  for (std::size_t i = 0; i < _errors.size() && i < _err_limit; ++i) {
    out += "\n";
    out += std::to_string(i + 1);
    out += ") ";
    ErrorTreeAccess::append_indented(out, _errors[i], 1U);
  }
  if (_errors.size() > _err_limit) {
    ErrorTreeAccess::append_multi_error_trailer(out, _err_limit, 0U);
  }
  return out;
}

Error to_single_error(std::vector<Error> _errors) {
  if (_errors.empty()) {
    return Error("Found 0 errors:");
  }
  if (_errors.size() == 1) {
    return std::move(_errors[0]);
  }
  ErrorTreeAccess::StoragePtr st(new ErrorTreeAccess::Storage());
  st->payload.emplace<ErrorTreeAccess::Storage::Multi>(
      ErrorTreeAccess::Storage::Multi{std::move(_errors)});
  return ErrorTreeAccess::make_with_storage(std::move(st));
}

Error make_field_not_found_error(const std::string_view _name) {
  auto name = std::string(_name);
  auto msg = "Field named '" + name + "' not found.";
  return make_nested_error(std::move(name), std::move(msg));
}

Error make_field_default_ctor_error(const std::string_view _name,
                                    const char* _what) {
  auto name = std::string(_name);
  auto msg = "Field named '" + name +
             "' not found, and its default value could not be constructed: " +
             (_what ? _what : "");
  return make_nested_error(std::move(name), std::move(msg));
}

Error make_default_construction_error(const std::string_view _type_name,
                                      const DefaultConstructReason _reason,
                                      const char* _what) {
  std::string_view reason = "it is read with rfl::DefaultIfMissing";
  if (_reason == DefaultConstructReason::default_val) {
    reason = "it contains rfl::DefaultVal";
  } else if (_reason == DefaultConstructReason::skip_input) {
    reason = "it skips one or more fields on input";
  }
  std::string msg;
  msg.reserve(128 + _type_name.size() + reason.size());
  msg.append("Could not default-construct ");
  msg.append(_type_name);
  msg.append(", which is required because ");
  msg.append(reason);
  msg.append(". Give every field a valid default value. Original error: ");
  if (_what) msg.append(_what);
  return Error(std::move(msg));
}

Error make_unused_index_error(const int _index) {
  return make_nested_error(static_cast<std::size_t>(_index),
                           "Value named '" + std::to_string(_index) +
                               "' not used.");
}

Error make_unused_field_error(const std::string_view _name) {
  auto name = std::string(_name);
  auto msg = "Value named '" + name + "' not used.";
  return make_nested_error(std::move(name), std::move(msg));
}

Error make_unused_field_with_default_error(const std::string_view _name) {
  auto name = std::string(_name);
  auto msg =
      "Value named '" + name +
      "' not used. Remove the rfl::NoExtraFields processor or add "
      "rfl::ExtraFields to avoid this error message.";
  return make_nested_error(std::move(name), std::move(msg));
}

Error make_tuple_element_parse_error(const std::size_t _index, Error&& _err) {
  return wrap_error("Failed to parse field " + std::to_string(_index) + ": ",
                    _index, std::move(_err));
}

Error make_tuple_too_many_fields_error(const std::size_t _size) {
  return Error("Expected " + std::to_string(_size) +
               " fields, but got at least one more.");
}

Error make_tuple_missing_required_error(const std::size_t _index) {
  return make_nested_error(
      _index,
      "Field " + std::to_string(_index) + " was required, but missing.");
}

Error make_tuple_default_ctor_error(const std::size_t _index,
                                    const char* _what) {
  return make_nested_error(
      _index,
      "Field " + std::to_string(_index) +
          " was missing, and its default value could not be constructed: " +
          (_what ? _what : ""));
}

Error make_stripped_view_too_many_fields_error(const std::size_t _size) {
  return Error("Expected a maximum of " + std::to_string(_size) +
               " fields, but got at least one more.");
}

Error make_tagged_union_unknown_tag_error(
    const std::string_view _discriminator_name,
    const std::string_view _disc_value, const bool _no_field_names,
    const std::vector<std::string>& _allowed_tags) {
  std::string msg;
  msg.append("Could not parse tagged union, could not match ");
  msg.append(_discriminator_name);
  msg.append(" '");
  msg.append(_disc_value);
  msg.append("'. The following tags are allowed: ");
  msg.append(internal::strings::join(", ", _allowed_tags));
  const ErrorDetail::PathSegment seg =
      _no_field_names
          ? ErrorDetail::PathSegment(std::size_t{0})
          : ErrorDetail::PathSegment(std::string(_discriminator_name));
  return make_nested_error(seg, std::move(msg));
}

Error make_tagged_union_missing_discriminator_error(
    const std::string_view _discriminator_name, const bool _no_field_names) {
  std::string msg;
  msg.reserve(96 + _discriminator_name.size());
  msg.append("Could not parse tagged union: Could not find field '");
  msg.append(_discriminator_name);
  msg.append("' or type of field was not a string.");
  const ErrorDetail::PathSegment seg =
      _no_field_names
          ? ErrorDetail::PathSegment(std::size_t{0})
          : ErrorDetail::PathSegment(std::string(_discriminator_name));
  return make_nested_error(seg, std::move(msg));
}

Error make_tagged_union_alternative_error(
    const std::string_view _discriminator_name,
    const std::string_view _disc_value, Error _e) {
  std::string prefix;
  prefix.reserve(56 + _discriminator_name.size() + _disc_value.size());
  prefix.append("Could not parse tagged union with discriminator ");
  prefix.append(_discriminator_name);
  prefix.append(" '");
  prefix.append(_disc_value);
  prefix.append("': ");
  return wrap_error(prefix, std::move(_e));
}

Error make_field_variant_unknown_field_error(
    const std::string_view _disc_value) {
  std::string msg;
  msg.reserve(64 + _disc_value.size());
  msg.append("Could not parse rfl::Variant, could not match field named '");
  msg.append(_disc_value);
  msg.append("'.");
  return Error(std::move(msg));
}

Error make_field_variant_field_error(const std::string_view _disc_value,
                                     Error _e) {
  std::string prefix;
  prefix.reserve(46 + _disc_value.size());
  prefix.append("Could not parse rfl::Variant with field '");
  prefix.append(_disc_value);
  prefix.append("': ");
  return wrap_error(prefix, std::string(_disc_value), std::move(_e));
}

void push_variant_error(std::vector<Error>& _errors, const std::size_t _cap,
                        Error&& _err) {
  if (_errors.empty()) {
    _errors.reserve(_cap);
  }
  _errors.emplace_back(std::move(_err));
}

Error finish_variant_errors(std::vector<Error> _errors) {
  std::vector<std::string> msgs;
  msgs.reserve(_errors.size());
  for (auto& e : _errors) {
    msgs.emplace_back(std::move(e).what());
  }
  return Error(to_single_error_message(
      std::move(msgs),
      "Could not parse the variant. Each of the possible alternatives failed "
      "for the following reasons: ",
      100000));
}

namespace schemaful {

Error make_union_index_out_of_bounds_error() {
  return Error("Could not parse union: Index out of bounds.");
}

}  // namespace schemaful

}  // namespace rfl::parsing
