#pragma once
#include <stddef.h>
#include <stdint.h>
int slow_put(int fd, const char* b, size_t n);  // > 0 so many went; 0 it takes nothing at the moment; -1 gone. Never waits
int slow_look(int fd, char* b, size_t n);       // what has come, without taking it. Never waits
bool slow_room(int fd, uint32_t ms);            // does it take something within so many ms?
