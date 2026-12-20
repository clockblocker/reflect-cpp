#include <benchmark/benchmark.h>
#include <rapidjson/document.h>
#include <simdjson.h>
#include <yyjson.h>

#include <array>
#include <iostream>
#include <nlohmann/json.hpp>
#include <rfl/json.hpp>
#include <type_traits>
#include <vector>

namespace person_read {

// ----------------------------------------------------------------------------

static const std::string json_string = R"(
    {
        "first_name": "Homer",
        "last_name": "Simpson",
        "children": [
            {
                "first_name": "Bart",
                "last_name": "Simpson",
                "children": []
            },
            {
                "first_name": "Lisa",
                "last_name": "Simpson",
                "children": []
            },
            {
                "first_name": "Maggie",
                "last_name": "Simpson",
                "children": []
            }
        ]
    }
)";

struct Person {
  std::string first_name;
  std::string last_name;
  std::vector<Person> children;
};

// ----------------------------------------------------------------------------
// nlohmann/json

std::vector<Person> nlohmann_to_children(const nlohmann::json &_val);

Person nlohmann_to_person(const nlohmann::json &_val);

std::vector<Person> nlohmann_to_children(const nlohmann::json &_arr) {
  std::vector<Person> children;
  for (const auto &val : _arr) {
    children.push_back(nlohmann_to_person(val));
  }
  return children;
}

Person nlohmann_to_person(const nlohmann::json &_val) {
  Person person;
  person.first_name = _val["first_name"].template get<std::string>();
  person.last_name = _val["last_name"].template get<std::string>();
  person.children = nlohmann_to_children(_val["children"]);
  return person;
}

static rfl::Result<Person> read_using_nlohmann() {
  try {
    auto val = nlohmann::json::parse(json_string);
    return nlohmann_to_person(val);
  } catch (std::exception &e) {
    return rfl::error(e.what());
  }
}

// ----------------------------------------------------------------------------
// rapidjson

std::vector<Person> rapidjson_to_children(const rapidjson::Value &_arr);

Person rapidjson_to_person(const rapidjson::Value &_val);

std::vector<Person> rapidjson_to_children(const rapidjson::Value &_arr) {
  std::vector<Person> children;
  for (auto it = _arr.Begin(); it != _arr.End(); ++it) {
    children.push_back(rapidjson_to_person(it->GetObject()));
  }
  return children;
}

Person rapidjson_to_person(const rapidjson::Value &_val) {
  Person person;
  person.first_name = _val["first_name"].GetString();
  person.last_name = _val["last_name"].GetString();
  person.children = rapidjson_to_children(_val["children"]);
  return person;
}

static rfl::Result<Person> read_using_rapidjson() {
  try {
    rapidjson::Document d;
    d.Parse(json_string.c_str());
    return rapidjson_to_person(d.GetObject());
  } catch (std::exception &e) {
    return rfl::error(e.what());
  }
}

// ----------------------------------------------------------------------------
// simdjson

std::vector<Person> simdjson_to_children(simdjson::ondemand::array _arr);

Person simdjson_to_person(simdjson::ondemand::object _val);

std::vector<Person> simdjson_to_children(simdjson::ondemand::array _arr) {
  std::vector<Person> children;
  for (auto val : _arr) {
    children.push_back(simdjson_to_person(val));
  }
  return children;
}

Person simdjson_to_person(simdjson::ondemand::object _val) {
  Person person;
  person.first_name = _val["first_name"].get_string().value();
  person.last_name = _val["last_name"].get_string().value();
  person.children = simdjson_to_children(_val["children"].get_array());
  return person;
}

static rfl::Result<Person> read_using_simdjson() {
  try {
    simdjson::ondemand::parser parser;
    auto padded_str = simdjson::padded_string(json_string);
    auto doc = parser.iterate(padded_str).value();
    return simdjson_to_person(doc.get_object());
  } catch (std::exception &e) {
    return rfl::error(e.what());
  }
}

// ----------------------------------------------------------------------------

static void BM_person_read_nlohmann(benchmark::State &state) {
  for (auto _ : state) {
    const auto res = read_using_nlohmann();
    if (!res) {
      std::cout << res.error().what() << std::endl;
    }
  }
}
BENCHMARK(BM_person_read_nlohmann);

static void BM_person_read_rapidjson(benchmark::State &state) {
  for (auto _ : state) {
    const auto res = read_using_rapidjson();
    if (!res) {
      std::cout << res.error().what() << std::endl;
    }
  }
}
BENCHMARK(BM_person_read_rapidjson);

static void BM_person_read_simdjson(benchmark::State &state) {
  for (auto _ : state) {
    const auto res = read_using_simdjson();
    if (!res) {
      std::cout << res.error().what() << std::endl;
    }
  }
}
BENCHMARK(BM_person_read_simdjson);

static void BM_person_read_reflect_cpp(benchmark::State &state) {
  for (auto _ : state) {
    const auto res = rfl::json::read<Person>(json_string);
    if (!res) {
      std::cout << res.error().what() << std::endl;
    }
  }
}
BENCHMARK(BM_person_read_reflect_cpp);

// ----------------------------------------------------------------------------

}  // namespace person_read
