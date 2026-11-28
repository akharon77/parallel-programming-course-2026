#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "schedule.hpp"

enum error_code : int {
  failure_exit_code,
  invalid_arguments_exit_code,
};

struct query {
  std::string from;
  std::string to;
  int day;
};

std::vector<query> load_queries(const std::string &path) {
  std::ifstream in(path);
  if (!in) {
    throw std::runtime_error("cannot open " + path);
  }

  query q;
  std::vector<query> queries;
  while (in >> q.from >> q.to >> q.day) {
    queries.push_back(q);
  }

  if (!in.eof()) {
    throw std::runtime_error("invalid query in " + path);
  }

  return queries;
}

int main(int argc, const char *argv[]) {
  if (argc > 3) {
    std::cerr << "usage: stage1 [schedule.bin] [queries.txt]" << std::endl;
    return invalid_arguments_exit_code;
  }

  const std::string schedule_path = argc > 1 ? argv[1] : "../data/schedule.bin";
  const std::string queries_path = argc > 2 ? argv[2] : "../data/queries.txt";

  try {
    const auto schedule = lab3::schedule::open(schedule_path);
    const auto queries = load_queries(queries_path);

    std::cout << "schedule: " << schedule.n_airports << " airports, "
              << schedule.n_airlines << " airlines, " << schedule.n_flights
              << " flights\n";

    std::cout << "queries: " << queries.size() << std::endl;
    for (std::size_t i = 0; i < queries.size(); ++i) {
      const query &q = queries[i];
      std::cout << "Q" << i + 1 << ' ' << q.from << ' ' << q.to << ' ' << q.day
                << std::endl;
    }
  } catch (const std::exception &e) {
    std::cerr << "error: " << e.what() << '\n';
    return failure_exit_code;
  }
}
