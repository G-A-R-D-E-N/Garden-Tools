#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::forms::tio {

struct OrderedReader {
  Parser& p;
  std::vector<std::string>& seen;
  bool matched{false};

  bool start(const char* sig) {
    if (matched || !p.at(sig)) {
      return false;
    }
    if (std::find(seen.begin(), seen.end(), sig) != seen.end()) {
      p.fail(std::string{"repeated "} + sig);
    }
    seen.emplace_back(sig);
    matched = true;
    return true;
  }

  OrderedReader& opt_text(const char* s, std::optional<std::string>& v) {
    if (start(s)) {
      v = p.text(p.take());
    }
    return *this;
  }
  OrderedReader& opt_raw(const char* s, std::optional<RawBytes>& v) {
    if (start(s)) {
      v = p.raw(p.take());
    }
    return *this;
  }
  OrderedReader& opt_link(const char* s, std::optional<FormKey>& v) {
    if (start(s)) {
      v = p.link(p.take());
    }
    return *this;
  }
  OrderedReader& opt_u8(const char* s, std::optional<std::uint8_t>& v) {
    if (start(s)) {
      v = p.u8(p.take());
    }
    return *this;
  }
  OrderedReader& opt_u32(const char* s, std::optional<std::uint32_t>& v) {
    if (start(s)) {
      v = p.u32(p.take());
    }
    return *this;
  }
  OrderedReader& opt_i32(const char* s, std::optional<std::int32_t>& v) {
    if (start(s)) {
      v = p.i32(p.take());
    }
    return *this;
  }
  OrderedReader& opt_f32(const char* s, std::optional<float>& v) {
    if (start(s)) {
      v = p.f32(p.take());
    }
    return *this;
  }
  OrderedReader& opt_flag(const char* s, bool& v) {
    if (start(s)) {
      p.sized(p.take(), 0);
      v = true;
    }
    return *this;
  }
  OrderedReader& opt_vec3(const char* s, std::optional<std::array<float, 3>>& v) {
    if (start(s)) {
      std::array<float, 3> a{};
      BinIn{p, p.sized(p.take(), 12)}.floats(a);
      v = a;
    }
    return *this;
  }
  OrderedReader& opt_links(const char* s, std::optional<std::vector<FormKey>>& v) {
    if (start(s)) {
      const auto data = p.multiple(p.take(), 4);
      std::vector<FormKey> keys;
      for (std::size_t o = 0; o < data.size(); o += 4) {
        keys.push_back(p.link_at(data, o));
      }
      v = std::move(keys);
    }
    return *this;
  }
  template <typename T, typename Fn>
  OrderedReader& opt_bin(const char* s, std::size_t sz, std::optional<T>& v, Fn&& fn) {
    if (start(s)) {
      T val{};
      BinIn in{p, p.sized(p.take(), sz)};
      fn(in, val);
      v = std::move(val);
    }
    return *this;
  }
  template <typename T, typename Fn>
  OrderedReader& many_bin(const char* s, std::size_t sz, std::vector<T>& v, Fn&& fn) {
    if (start(s)) {
      do {
        T item{};
        BinIn in{p, p.sized(p.take(), sz)};
        fn(in, item);
        v.push_back(std::move(item));
      } while (p.at(s));
    }
    return *this;
  }
  template <typename T, typename ReadFn, typename WriteFn>
  OrderedReader& custom(const char* s, T& v, ReadFn&& rf, WriteFn&&) {
    if (start(s)) {
      rf(p, v);
    }
    return *this;
  }
};

struct OrderedWriter {
  Builder& b;
  std::string_view target;

  OrderedWriter& opt_text(const char* s, const std::optional<std::string>& v) {
    if (target == s && v) {
      b.add_text(s, *v);
    }
    return *this;
  }
  OrderedWriter& opt_raw(const char* s, const std::optional<RawBytes>& v) {
    if (target == s && v) {
      b.add(s, *v);
    }
    return *this;
  }
  OrderedWriter& opt_link(const char* s, const std::optional<FormKey>& v) {
    if (target == s && v) {
      b.add_link(s, *v);
    }
    return *this;
  }
  OrderedWriter& opt_u8(const char* s, const std::optional<std::uint8_t>& v) {
    if (target == s && v) {
      b.add_u8(s, *v);
    }
    return *this;
  }
  OrderedWriter& opt_u32(const char* s, const std::optional<std::uint32_t>& v) {
    if (target == s && v) {
      b.add_u32(s, *v);
    }
    return *this;
  }
  OrderedWriter& opt_i32(const char* s, const std::optional<std::int32_t>& v) {
    if (target == s && v) {
      b.add_i32(s, *v);
    }
    return *this;
  }
  OrderedWriter& opt_f32(const char* s, const std::optional<float>& v) {
    if (target == s && v) {
      b.add_f32(s, *v);
    }
    return *this;
  }
  OrderedWriter& opt_flag(const char* s, bool v) {
    if (target == s && v) {
      b.add(s, RawBytes{});
    }
    return *this;
  }
  OrderedWriter& opt_vec3(const char* s, const std::optional<std::array<float, 3>>& v) {
    if (target == s && v) {
      BinOut out{b};
      out.floats(*v);
      b.add(s, out.take());
    }
    return *this;
  }
  OrderedWriter& opt_links(const char* s, const std::optional<std::vector<FormKey>>& v) {
    if (target == s && v) {
      Out out;
      for (const auto& k : *v) {
        out.u32(b.id(k));
      }
      b.add(s, out.take());
    }
    return *this;
  }
  template <typename T, typename Fn>
  OrderedWriter& opt_bin(const char* s, std::size_t, const std::optional<T>& v, Fn&& fn) {
    if (target == s && v) {
      BinOut out{b};
      fn(out, *v);
      b.add(s, out.take());
    }
    return *this;
  }
  template <typename T, typename Fn>
  OrderedWriter& many_bin(const char* s, std::size_t, const std::vector<T>& v, Fn&& fn) {
    if (target == s) {
      for (const auto& item : v) {
        BinOut out{b};
        fn(out, item);
        b.add(s, out.take());
      }
    }
    return *this;
  }
  template <typename T, typename ReadFn, typename WriteFn>
  OrderedWriter& custom(const char* s, const T& v, ReadFn&&, WriteFn&& wf) {
    if (target == s) {
      wf(b, v);
    }
    return *this;
  }
};

template <typename T, typename Codec>
void decode_ordered(Parser& p, T& out, std::vector<std::string>& stored_order, Codec&& codec) {
  while (p.more()) {
    OrderedReader r{p, stored_order};
    codec(r, out);
    if (!r.matched) {
      break;
    }
  }
  p.finish();
}

template <typename T, std::size_t N, typename Codec>
std::vector<Subrecord> encode_ordered(const Plugin& plugin, const T& value,
                                      const std::vector<std::string>& stored_order,
                                      const std::array<const char*, N>& canonical_order, Codec&& codec) {
  Builder b{plugin};
  std::vector<std::string_view> done;
  const auto run = [&](std::string_view signature) {
    if (std::find(done.begin(), done.end(), signature) != done.end()) {
      return;
    }
    done.push_back(signature);
    OrderedWriter w{b, signature};
    codec(w, value);
  };
  for (const auto& signature : stored_order) {
    run(signature);
  }
  for (const char* signature : canonical_order) {
    run(signature);
  }
  return b.take();
}

}  // namespace fo4::forms::tio
