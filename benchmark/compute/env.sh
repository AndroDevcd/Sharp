# The Sharp this suite is written and checked with on this machine (sourced:  source benchmark/compute/env.sh):
# the working tree's compiler and library, and a VM built from it (build/bench_numbers/diagnostic/setup_new.sh).
# Another build: set SHARP and SHARPC yourself. Nothing here is needed where `sharp` and `sharpc` are on the PATH.
export SHARP="$HOME/diag2/out/sharp"
export SHARPC="$HOME/calltest/out/sharp $HOME/diag2/sharpc_new -stdlib $HOME/diag2/csrc/stdlib"
