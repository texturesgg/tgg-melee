/* A stage with code of its own (TGG_STAGE), and a song file of its own (made
 * by make.sh). Logs its number at init and when its match starts. */
#include "tgg/content.h"
#include "tgg/events.h"
#include "tgg/stages.h"

#include <melee/gr/grlast.h>
#include <melee/gr/types.h>

static StageData code_fd;
TGG_STAGE("code-fd", code_fd);

static void (*fd_start)(void);

static void start(void)
{
    tgg_log("code-fd starting, as stage %d", tgg_content_stage_number("test.stage-code/code-fd"));
    fd_start();
}

static void init(void)
{
    code_fd = grNLa_StageData;
    fd_start = code_fd.on_start;
    code_fd.on_start = start;
    int kind = tgg_content_stage_number("test.stage-code/code-fd");
    tgg_log("stage %d is %s (%s), %d kinds", kind, tgg_content_stage_id(kind), tgg_content_stage_name(tgg_content_stage_id(kind)),
            tgg_content_stage_count());
}
TGG_INIT(init);
