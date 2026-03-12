#include "videonoise.h"

// Тонкая точка входа: вся логика CLI и обработки живет в videonoise::run.
int main(int argc, char** argv) {
    return videonoise::run(argc, argv);
}
