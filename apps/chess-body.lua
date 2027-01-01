-- Each record is the board from the solver's side (top left first), the side to
-- move, the number of moves to find, then the moves as pairs of squares (40 + index).
local COUNT=PER_LEVEL
-- Saved: the level, then for each level the puzzle number and the moves already played. Then whether the
-- level was picked at random, the last such level plus one, and two bytes of chance. Then the progress.
local RANDOM,PICKED,CHANCE=29,30,31
local s,b,out={},{},{}
local base,stir=0,0
local steps,over,mark1,mark2,note
local DONE=400
local NAMES={"Mate in 1","Mate in 2","Mate in 3","Fork","Pin","Skewer","Discovered Attack","Sacrifice","Endgame"}
local function last() return COUNT end
-- progress
local function number() return s[base+1]+256*s[base+2] end
local function row() return COUNT*s[1]+number() end
local function play(a,z)
  local p=b[a]
  b[z]=p; b[a]=46
  -- A pawn that crosses the board becomes a queen.
  if p|32==112 and (z<9 or z>56) then b[z]=p+1 end
end
local function load(n,read)
  if n<1 or n>COUNT then n=1 end
  s[base+1]=n%256; s[base+2]=n//256; s[base+3]=0
  for i=1,64 do b[i]=read(row(),i) end
  steps=read(row(),66)-48
  over=false; mark1=0; mark2=0; note=nil
end
local function square(read,i) return read(row(),66+i)-39 end
-- Plays the solver's next move and the reply to it.
local function advance(read)
  local i=4*s[base+3]
  play(square(read,i+1),square(read,i+2))
  mark1=square(read,i+1); mark2=square(read,i+2)
  s[base+3]=s[base+3]+1
  if s[base+3]==steps then over=true; mark(s[1],number()); return end
  mark1=square(read,i+3); mark2=square(read,i+4)
  play(mark1,mark2)
end
local function open(read)
  base=1+3*s[1]
  local n,played=number(),s[base+3]
  load(n,read)
  if n==number() and played<=steps then
    for _=1,played do advance(read) end
  end
end
-- Opens the next unsolved puzzle of any level that has one.
local function pick(read)
  local left=0
  for i=0,8 do if tally[i]<COUNT then left=left+1 end end
  local all=left==0
  local chance=((s[CHANCE]+256*s[CHANCE+1]+stir)%65536*25173+13849)%65536
  s[CHANCE]=chance%256; s[CHANCE+1]=chance//256
  local skip=chance//256%(all and 9 or left)
  for i=0,8 do
    if all or tally[i]<COUNT then
      if skip==0 then s[1]=i; break end
      skip=skip-1
    end
  end
  s[PICKED]=s[1]+1
  open(read)
  if isSolved(s[1],number()) then load(nextPuzzle(number()),read) end
end
return function(k,saved,read,passed)
  local mine=0
  stir=(stir*31+k+passed)%65536
  local hint=s[RANDOM]==1 and 101 or 102
  if k==0 then
    for i=1,1024 do s[i]=saved(i) end
    if s[1]>8 then s[1]=0 end
    if s[RANDOM]>1 then s[RANDOM]=0 end
    if s[PICKED]>9 then s[PICKED]=0 end
    count()
    open(read)
  elseif k>120 then
    if k==121 and s[RANDOM]==0 then
      s[RANDOM]=1
      -- Go on with the last pick, unless it is solved.
      if s[PICKED]>0 then s[1]=s[PICKED]-1; open(read) end
      if s[PICKED]==0 or isSolved(s[1],number()) then pick(read) end
    elseif k>121 and k<131 and (s[RANDOM]==1 or k-122~=s[1]) then
      s[RANDOM]=0; s[1]=k-122; open(read)
    end
  elseif over and k~=101 then -- only Next is left
  elseif over or s[RANDOM]==1 and k==102 then
    -- Random moves the level on too, so that a skipped puzzle does not come straight back.
    load(nextPuzzle(number()),read)
    if s[RANDOM]==1 then pick(read) end
  elseif s[RANDOM]==0 and k==101 then load(number()>1 and number()-1 or COUNT,read)
  elseif k==103 then load(number()+1,read)
  elseif k<=64 or k==hint then
    mine=read(row(),65)==119 and 0 or 32
    local from,to=square(read,4*s[base+3]+1),square(read,4*s[base+3]+2)
    note=nil
    if k==hint then
      -- The first hint shows the piece, the second where it goes.
      if mark1==from and mark2==0 then mark2=to
      else mark1=from; mark2=0 end
    elseif b[k]~=46 and b[k]&32==mine then
      mark1=mark1==k and mark2==0 and 0 or k; mark2=0
    elseif mark1>0 and b[mark1]~=46 and b[mark1]&32==mine then
      if mark1==from and k==to then advance(read)
      else mark1=0; mark2=0; note=s[1]<3 and s[RANDOM]==0 and "Not that move" or "Try another move" end
    end
  end
  for i=1,64 do
    local p=b[i]==46 and 32 or b[i]
    out[i]=(i==mark1 or i==mark2) and -p or p
  end
  local msg=over and (s[1]<3 and "Checkmate" or "Solved") or note or read(row(),65)==119 and "White to play" or "Black to play"
  local random=s[RANDOM]==1
  local total=0
  for i=0,8 do total=total+tally[i] end
  return msg,over and "*Next" or random and "Hint|>" or "<|Hint|>",out,s,nil,
    menu((random and "*" or "").."Random:"..total.." of "..9*COUNT,random)
end,{columns=8,rows=8,chess=true}
