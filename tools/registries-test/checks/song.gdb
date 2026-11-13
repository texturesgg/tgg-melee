# song.gdb: the first added song (98) starts streaming from its /added/ file (README.md). Prints
# its disc entry number (not -1) and the stream's handle (not -1)
set pagination off
set breakpoint pending on
break getHPSFile if arg0 >= 0x62
run
delete
break HSD_AudioPStreamStartChParam
continue
print (int) DVDConvertPathToEntrynum(path)
finish
print AXDriver_804D6038
kill
quit
