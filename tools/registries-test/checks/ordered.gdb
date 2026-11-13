# ordered.gdb: in a match, the Ordered stage rule's next 100 stages (README.md). Prints
# ORD <index> <stage kind>: the 29 vanilla in the stage select's order, then the added ones
set pagination off
break Ground_801C24F8
run
delete
print ((void (*)(void)) &gm_8016468C)()
set $r = ((GameRules* (*)(void)) &gmMainLib_GetGameRules)()
print $r
print $r->stage_sel
set var $r->stage_sel = 2
print $r->stage_sel
set $s = (SSSData*) calloc(1, sizeof(SSSData))
set var $s->vs.ordered_stage_index = -1
set $n = 0
while $n < 100
  print ((void (*)(SSSData*)) &gm_80167FC4)($s)
  printf "ORD %d %d\n", $s->vs.ordered_stage_index, $s->force_stage_id
  set $n = $n + 1
end
kill
quit
