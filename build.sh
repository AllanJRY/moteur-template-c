#!/bin/bash

# if [ -z "$1" ]; then
#     echo "target of build should be specified: 'main' or 'pool' etc"
#     exit
# fi

# if [ "$1" != "main" ] && [ "$1" != "pool" ]; then
#     echo "invalid target: $1, available: `main` or `pool`"
#     exit
# fi

if [ ! -d "output/" ] ; then 
    mkdir "output" ; 
fi

clang -g3 -march=native -fsanitize=address -std=c99 \
 -Wall -Wextra -Wshadow -Wundef \
 -pedantic \
 -Iinclude -Isrc \
 -DDEBUG \
 src/main.c -o output/mt

