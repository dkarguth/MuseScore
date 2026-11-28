#!/usr/bin/perl
# SPDX-License-Identifier: GPL-3.0-only
#
# Copies the engine's resources (what its .qrc files list) into a folder laid
# out like the source tree, for packaged builds without Qt.
#
#   copy-resources.pl <MuseScore source root> <dest>

use strict;
use warnings;
use Cwd qw(abs_path);
use File::Basename qw(dirname);
use File::Copy qw(copy);
use File::Path qw(make_path);

my ($root, $dest) = @ARGV;
die "usage: $0 <source root> <dest>\n" unless defined $root && defined $dest;
$root = abs_path($root);

sub copy_file {
    my ($file) = @_; # absolute path inside $root
    my $rel = substr($file, length($root) + 1);
    my $target = "$dest/$rel";
    make_path(dirname($target));
    copy($file, $target) or die "can't copy $file: $!\n";
}

my @qrcs = ("$root/src/engraving/engraving.qrc", sort glob("$root/src/engraving/data/fonts/*.qrc"));
my $count = 0;
for my $qrc (@qrcs) {
    copy_file($qrc);
    open(my $fh, '<:encoding(UTF-8)', $qrc) or die "can't read $qrc: $!\n";
    my $text = do { local $/; <$fh> };
    close($fh);
    while ($text =~ m{<file(?:\s+alias="[^"]+")?\s*>([^<]+)</file>}g) {
        my $file = abs_path(dirname($qrc) . "/$1") or die "missing resource $1 in $qrc\n";
        copy_file($file);
        $count++;
    }
}

# The composer's own: the toolbar icon font and the built-in SATB template (File > New)
my @extra = ("$root/src/framework/ui/data/MusescoreIcon.ttf",
             grep { -f } glob("$root/share/templates/02-Choral/04-SATB_Closed_Score/*"));
for my $file (@extra) {
    -f $file or die "missing $file\n";
    copy_file($file);
    $count++;
}
print "resources: $count files from " . scalar(@qrcs) . " .qrc files and the composer's own\n";
