/* tgg-melee host: starts aurora and runs the game. */
#include <aurora/aurora.h>
#include <aurora/main.h>

int main(int argc, char* argv[])
{
    const AuroraConfig config = {
        .appName = "tgg-melee",
    };
    aurora_initialize(argc, argv, &config);
    aurora_shutdown();
    return 0;
}
