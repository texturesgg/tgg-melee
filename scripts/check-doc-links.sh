#!/usr/bin/env bash
# Checks every https://textures.gg/docs/mods/<version>/<page>#<anchor> link in what
# the port ships (headers, cmake, loader and host messages, docs): the page must be a
# file in docs/ and the anchor one of its headings, by GitHub's rules (lowercase,
# spaces to hyphens, punctuation removed). Also fails on a GitHub blob, tree or raw URL of the texturesgg repositories.
# Usage: scripts/check-doc-links.sh
set -eu
cd "$(dirname "$0")/.."
git ls-files -- mods host docs CMakeLists.txt README.md | grep -v 'check-doc-links' | perl -e '
use strict; use warnings;
my %anchors;
for my $p (glob "docs/*.md") {
    (my $page = $p) =~ s{docs/(.*)\.md}{$1};
    open my $f, "<", $p or die; my ($fence, %seen) = (0);
    while (<$f>) {
        if (/^\s*```/) { $fence = !$fence; next }
        next if $fence;
        next unless /^#{1,6}\s+(.*?)\s*#*\s*$/;
        my $t = $1; $t =~ s/[`*]//g; $t =~ s/\[([^\]]*)\]\([^)]*\)/$1/g;
        my $a = lc $t; $a =~ s/[^\w\- ]//g; $a =~ s/ /-/g;
        my $n = $seen{$a}++; $anchors{$page}{$n ? "$a-$n" : $a} = 1;
    }
}
my $bad = 0;
while (my $file = <STDIN>) {
    chomp $file;
    open my $f, "<", $file or next; local $/; my $text = <$f>; close $f;
    next unless defined $text && utf8::decode($text) || 1;
    while ($text =~ m{https://textures\.gg/docs/mods/([^/\s]+)/([\w-]+)(?:#([\w-]+))?}g) {
        my ($ver, $page, $anc) = ($1, $2, $3);
        if (!$anchors{$page}) { print "$file: no docs page $page: $&\n"; $bad++ }
        elsif (defined $anc && !$anchors{$page}{$anc}) { print "$file: no anchor $anc in $page.md: $&\n"; $bad++ }
    }
    if ($text =~ m{github\.com/texturesgg/[\w.-]+/(blob|tree|raw)/|raw\.githubusercontent\.com}) {
        print "$file: raw GitHub file URL\n"; $bad++;
    }
}
print "doc links: ", ($bad ? "FAILED" : "ok"), "\n";
exit($bad ? 1 : 0);
'
