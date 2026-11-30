#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "schedule.hpp"

namespace stage1 {

enum error_code : int {
  failure_exit_code,
  invalid_arguments_exit_code,
};

struct query {
  std::string from;
  std::string to;
  int day;
};

struct flight_data {
  int32_t dep;
  int32_t arr;
  int32_t base_price;
  int32_t from;
  int32_t to;
};

struct indexed_flight {
  int32_t id;
  int32_t dep;
};

struct flight_index {
  std::vector<flight_data> flights;
  std::unordered_map<std::string, int32_t> airport_ids_by_code;
  std::vector<std::vector<indexed_flight>> flights_from;
  std::vector<std::unordered_map<int32_t, std::vector<indexed_flight>>>
      flights_between;
};

struct route {
  int32_t price;
  int32_t duration;
  int32_t first_id;
  int32_t second_id = -1;
  int32_t third_id = -1;
};

struct search_result {
  uint64_t count = 0;
  std::vector<route> top;
};

struct program_options {
  std::string schedule_path = "../data/schedule.bin";
  std::string queries_path = "../data/queries.txt";
  std::vector<int> query_numbers;
  size_t thread_count = 1;
  size_t chunk_size = 64;
  bool show_worker_stats = false;
};

using flight_iterator = std::vector<indexed_flight>::const_iterator;

std::vector<query> load_queries(const std::string &path);
flight_index build_flight_index(const lab3::schedule &schedule);

std::pair<flight_iterator, flight_iterator>
departure_range(const std::vector<indexed_flight> &flights, int32_t begin_mins,
                int32_t end_mins);
int32_t airport_id(const flight_index &index, const std::string &code);

void add_route(std::vector<route> &top, const route &candidate);
void merge_result(search_result &result, const search_result &part);

std::vector<int> parse_query_numbers(std::string_view text);
size_t parse_positive(std::string_view value);
std::vector<size_t> select_queries(const std::vector<int> &query_numbers,
                                   size_t query_count);

void print_result(size_t query_index, const query &q,
                  const search_result &result,
                  std::chrono::milliseconds elapsed);
void print_worker_stats(const std::vector<uint64_t> &worker_counts);

} // namespace stage1
