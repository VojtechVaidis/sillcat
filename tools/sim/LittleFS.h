#pragma once
#include <Arduino.h>
struct File{operator bool()const{return false;} size_t position(){return 0;} bool seek(uint32_t){return false;} int read(uint8_t*,size_t){return 0;} size_t size()const{return 0;} void close(){}};
struct FS_{File open(const char*,const char*){return {};}}; extern FS_ LittleFS;
