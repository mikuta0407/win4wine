# The NAME=VALUE lines of an upstream.env as a set
{ lib, file }:
lib.listToAttrs (map (line: let m = builtins.match "([A-Z_]+)=(.*)" line; in lib.nameValuePair (lib.elemAt m 0) (lib.elemAt m 1))
  (lib.filter (line: builtins.match "[A-Z_]+=.*" line != null) (lib.splitString "\n" (builtins.readFile file))))
