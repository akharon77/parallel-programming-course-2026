#!/bin/bash
common=(src/stage1_common.cpp src/schedule.cpp)
g++ -O1 -std=c++20 -Wall -Wextra src/stage1_sequential.cpp "${common[@]}" -o out/stage1_sequential
g++ -O1 -std=c++20 -Wall -Wextra -pthread src/stage1_static.cpp "${common[@]}" -o out/stage1_static
g++ -O1 -std=c++20 -Wall -Wextra -pthread src/stage1_pool.cpp "${common[@]}" -o out/stage1_pool
