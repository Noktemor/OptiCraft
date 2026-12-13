#pragma once
#include <string>

struct Crypt_Tracker {
    std::string title, detail;
    unsigned signals=0;
    bool secured=false;
};
