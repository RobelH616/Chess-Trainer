#!/usr/bin/env bash
# SPRT: does a change make the engine stronger?
#
#   tools/sprt.sh path/to/new_engine path/to/base_engine
#
# Uses fastchess (https://github.com/Disservin/fastchess, MIT), run as a
# separate program. Tests H0: elo <= 0 vs H1: elo >= 5 at alpha = beta = 0.05;
# stops automatically once either hypothesis is accepted. Needs an opening
# book in EPD/PGN form (e.g. UHO_Lichess_4852_v1.epd from the Stockfish books repo).
set -euo pipefail
NEW=${1:?new engine}; BASE=${2:?base engine}
BOOK=${BOOK:-books/UHO_Lichess_4852_v1.epd}
fastchess \
  -engine cmd="$NEW" name=new \
  -engine cmd="$BASE" name=base \
  -each tc=8+0.08 option.Hash=16 \
  -openings file="$BOOK" format=epd order=random \
  -rounds 20000 -games 2 -repeat -concurrency "${CONCURRENCY:-4}" \
  -sprt elo0=0 elo1=5 alpha=0.05 beta=0.05 \
  -pgnout file=sprt.pgn
