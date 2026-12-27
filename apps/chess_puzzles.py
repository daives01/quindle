"""Choose chess puzzles for each category: mates in 1, 2 and 3, then popular tactics.

Reads the start of the Lichess puzzle database (CC0, https://database.lichess.org) and writes chess-puzzles.txt:
  zstd -dc lichess_db_puzzle.csv.zst | head -1200000 > p.csv
  uv run --with chess python apps/chess_puzzles.py p.csv
Mates are searched in full: every solution move is the only one that works. Tactics rely on Lichess for that.
"""
import csv,chess,random,sys
from pathlib import Path
WANT=500
# In the order of the menu, with the Lichess theme.
LEVELS=['mateIn1','mateIn2','mateIn3','fork','pin','skewer','discoveredAttack','sacrifice','endgame']
# The rarest first, so that a puzzle with several themes goes where it is needed most.
TACTICS=['skewer','discoveredAttack','pin','fork','sacrifice','endgame']
TRY=80  # candidates per 100 rating points
def mates(b):
    out=[]
    for m in b.legal_moves:
        b.push(m)
        if b.is_checkmate(): out.append(m)
        b.pop()
    return out
def forces(b, m, n):
    """Whether m mates in at most n moves against every reply."""
    b.push(m)
    try:
        if b.is_checkmate(): return True
        if n == 1 or b.is_stalemate(): return False
        # Checks first: they leave the fewest replies to look at.
        for reply in list(b.legal_moves):
            b.push(reply)
            ok = bool(mates(b)) if n == 2 else any(forces(b, x, n - 1) for x in ordered(b))
            b.pop()
            if not ok: return False
        return True
    finally: b.pop()
def ordered(b): return sorted(b.legal_moves, key=lambda x: not b.gives_check(x))
def plain(b,m):
    if m.promotion not in (None,chess.QUEEN) or b.is_castling(m) or b.is_en_passant(m): return False
    return True
def quiet(b): return not b.has_legal_en_passant() and not any(b.is_castling(m) for m in b.legal_moves)
def sq(s,w):  # index from the solver's side, top left first
    i=(7-chess.square_rank(s))*8+chess.square_file(s)
    return i if w else 63-i
def make(r,level):
    b=chess.Board(r['FEN']); mv=[chess.Move.from_uci(m) for m in r['Moves'].split()]
    b.push(mv[0]); mv=mv[1:]
    mate=level.startswith('mate'); n=(len(mv)+1)//2
    if len(mv)%2==0 or n>3 or mate and n!=int(level[-1]): return None
    w=b.turn; cells=['.']*64
    for s,p in b.piece_map().items(): cells[sq(s,w)]=p.symbol()
    enc=''
    for i,m in enumerate(mv):
        if not plain(b,m): return None
        if i%2==0:
            if not quiet(b): return None
            left=n-i//2
            if mate and any(forces(b,x,left)!=(x==m) for x in ordered(b)): return None
            if mate and left>1 and any(forces(b,x,left-1) for x in ordered(b)): return None
            if not mate and mates(b): return None
        enc+=chr(40+sq(m.from_square,w))+chr(40+sq(m.to_square,w)); b.push(m)
    if b.is_checkmate()!=mate: return None
    return ''.join(cells)+('w' if w else 'b')+str(n)+enc.ljust(10)
def job(r_n): return make(*r_n)
def level_of(themes):
    for t in LEVELS[:3]:
        if t in themes: return t
    if any('mate' in t.lower() for t in themes): return None
    return next((t for t in TACTICS if t in themes),None)
if __name__=='__main__':
    rows={k:[] for k in LEVELS}
    for r in csv.DictReader(open(sys.argv[1],errors='replace')):
        try: good=int(r['Popularity'])>=90 and int(r['NbPlays'])>=1000 and int(r['RatingDeviation'])<90
        except (TypeError,ValueError): continue
        level=good and level_of(r['Themes'].split())
        if level: rows[level].append(r)
    print({k:len(v) for k,v in rows.items()},file=sys.stderr)
    from multiprocessing import Pool
    rng=random.Random(64); out=[]
    with Pool(6) as pool:
        for n in LEVELS:
            # An even spread of ratings, written from easy to hard.
            rng.shuffle(rows[n]); buckets={}
            for r in rows[n]: buckets.setdefault(int(r['Rating'])//100,[]).append(r)
            tries=sorted((r for b in buckets.values() for r in b[:TRY]),key=lambda r:(int(r['Rating']),r['PuzzleId']))
            found=[e for e in pool.map(job,[(r,n) for r in tries],chunksize=4) if e]
            found=list(dict.fromkeys(found))
            print(n,'tried',len(tries),'found',len(found),tries[0]['Rating'],tries[-1]['Rating'],file=sys.stderr)
            assert len(found)>=WANT,n
            out+=[found[i*len(found)//WANT] for i in range(WANT)]
    assert all(len(e)==76 for e in out) and len(set(out))==len(out)
    Path(__file__).with_name('chess-puzzles.txt').write_text('\n'.join(out)+'\n')
