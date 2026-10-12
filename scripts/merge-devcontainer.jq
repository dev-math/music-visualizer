# Deep-merges a personal devcontainer config into the project one.
# Arrays are concatenated so personal mounts/runArgs add to the project's
# instead of replacing them.
#
#   jq --slurpfile personal personal.json -f scripts/merge-devcontainer.jq \
#       .devcontainer/devcontainer.json
def merge(a; b):
  if (a | type) == "object" and (b | type) == "object" then
    reduce (b | keys_unsorted[]) as $k (a; .[$k] = merge(a[$k]; b[$k]))
  elif (a | type) == "array" and (b | type) == "array" then a + b
  elif b == null then a
  else b
  end;

merge(.; $personal[0])
