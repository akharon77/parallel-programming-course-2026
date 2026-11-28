#!/bin/bash
g++ -O1 -std=c++20 -Wall -Wextra src/stage1_sequential.cpp src/schedule.cpp -o out/stage1_sequential
g++ -O1 -std=c++20 -Wall -Wextra src/stage1_static.cpp src/schedule.cpp -o out/stage1_static
