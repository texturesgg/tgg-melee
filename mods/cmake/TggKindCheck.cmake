# Warns where a mod compares a fighter's own kind with a vanilla fighter: a
# fighter a mod adds has its own kind and behaves as its base, so
# `fp->kind == Ft_Kind_Zelda` is false for a Zelda clone, and the clone quietly
# loses whatever the check was for. tgg_add_mod runs it on the mod's sources:
#
#   cmake -D "sources=<a.c|b.c>" -P TggKindCheck.cmake
#
# It looks for `->kind` (or ftLib_GetKind(...)) next to `==`/`!=` and an
# Ft_Kind_ name, and for `switch (x->kind)` with Ft_Kind_ cases. Lines that
# already go through FT_CODE or tgg_fighter_is are fine. It never fails the
# build; the text is for people.
if(NOT DEFINED sources)
    message(FATAL_ERROR "TggKindCheck.cmake: -D sources=... is required")
endif()
string(REPLACE "|" ";" sources "${sources}")

set(raw "(->kind|ftLib_GetKind *\\([^()]*\\))")
foreach(source IN LISTS sources)
    if(NOT EXISTS "${source}")
        continue()
    endif()
    file(STRINGS "${source}" lines)
    set(n 0)
    set(pending_switch "")
    foreach(line IN LISTS lines)
        math(EXPR n "${n} + 1")
        if(line MATCHES "FT_CODE|tgg_fighter_is")
            continue()
        endif()
        set(what "")
        if(line MATCHES "${raw} *[!=]= *(Ft_Kind_[A-Za-z0-9_]+)")
            set(what "${CMAKE_MATCH_2}")
        elseif(line MATCHES "(Ft_Kind_[A-Za-z0-9_]+) *[!=]= *[A-Za-z0-9_>.-]*${raw}")
            set(what "${CMAKE_MATCH_1}")
        endif()
        if(NOT what STREQUAL "")
            message(NOTICE "warning: ${source}:${n}: compares a fighter's own kind with ${what}; a fighter a mod "
                "adds has its own kind and behaves as its base, so this is false for a clone. "
                "Use tgg_fighter_is(fp, ${what}) (tgg/fighters.h), or FT_CODE(fp->kind) == ${what}")
        endif()
        if(line MATCHES "switch *\\( *[A-Za-z0-9_]+${raw} *\\)")
            set(pending_switch "${n}")
        elseif(NOT pending_switch STREQUAL "" AND line MATCHES "case +(Ft_Kind_[A-Za-z0-9_]+)")
            message(NOTICE "warning: ${source}:${pending_switch}: switches on a fighter's own kind with "
                "${CMAKE_MATCH_1} among its cases; a fighter a mod adds has its own kind and behaves as "
                "its base, so a clone takes the default. Use switch (FT_CODE(fp->kind))")
            set(pending_switch "")
        elseif(line MATCHES "^}")
            set(pending_switch "")
        endif()
    endforeach()
endforeach()
