# Deep-merges two optional overlays into the project devcontainer config: the
# personal one (yours, everywhere) and then the extra one (this checkout only,
# so it wins). Arrays are concatenated, so an overlay's mounts and runArgs add
# to the project's instead of replacing them. An overlay that is absent is
# passed as /dev/null and slurps to nothing, which the merge ignores.
#
#   jq --slurpfile personal personal.json --slurpfile extra extra.json \
#       -f scripts/merge-devcontainer.jq .devcontainer/devcontainer.json
# $a and $b, not a and b: a jq function's plain parameters are filters, and
# inside the reduce they would be re-evaluated against the accumulator rather
# than against the value passed in -- which merged the personal overlay a
# second time and gave every one of its mounts twice.
def merge($a; $b):
  if ($a | type) == "object" and ($b | type) == "object" then
    reduce ($b | keys_unsorted[]) as $k ($a; .[$k] = merge($a[$k]; $b[$k]))
  elif ($a | type) == "array" and ($b | type) == "array" then $a + $b
  elif $b == null then $a
  else $b
  end;

merge(merge(.; $personal[0]); $extra[0])
