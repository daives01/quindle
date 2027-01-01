-- icon
-- ...........##...........
-- ...........##...........
-- ...........##...........
-- ...........##...........
-- ....##.....##.....##....
-- ....###.########.###....
-- .....##############.....
-- ......##..########......
-- .....##....########.....
-- .....##....########.....
-- .....###..#########.....
-- ########################
-- ########################
-- .....##############.....
-- .....##############.....
-- .....##############.....
-- ......############......
-- .....##############.....
-- ....###.########.###....
-- ....##.....##.....##....
-- ...........##...........
-- ...........##...........
-- ...........##...........
-- ...........##...........
-- Each byte is covered (0), open (1) or flagged (2), plus four for a mine.
-- Saved: the level, then from byte 269 a board and its four state bytes per level. Then the times.
-- Older versions kept their 9 by 9 boards and times before that.
local W,H=10,12
local N=W*H
local SEED,PLANTED,FLAG,STATE=N+1,N+2,N+3,N+4
local BOARDS=268
local s,board,queue,save={},{},{},{}
local MINES={15,21,27}
local mines=15
local function clock(t)
  local m,s=t//60%60,t%60
  return (t<3600 and "" or t//3600 ..(m<10 and ":0" or ":"))..m..(s<10 and ":0" or ":")..s
end
local function reset(seed)
  for i=1,STATE do s[i]=0 end
  for i=1,N do board[i]=-32 end
  s[SEED]=seed
end
local function near(i,j)
  local dx=(i-1)%W-(j-1)%W
  local dy=(i-1)//W-(j-1)//W
  return dx>=-1 and dx<=1 and dy>=-1 and dy<=1
end
local function flags(around)
  local n=0
  for i=1,N do
    if s[i]%4==2 and (not around or near(i,around)) then n=n+1 end
  end
  return n
end
local function plant(first)
  local seed=s[SEED]*83+first
  local n=0
  -- A shuffled list guarantees termination and a clear first neighborhood.
  local pool=queue
  for i=1,N do
    if not near(i,first) then n=n+1; pool[n]=i end
  end
  for _=1,mines do
    seed=(seed*25173+13849)%65536
    local j=seed%n+1
    s[pool[j]]=s[pool[j]]+4
    pool[j]=pool[n]; n=n-1
  end
  s[PLANTED]=1
end
-- Open cells keep their clue in the display grid until the next board.
local function reveal(i)
  local n=0
  local x,y=(i-1)%W,(i-1)//W
  for dy=-1,1 do
    for dx=-1,1 do
      local a,b=x+dx,y+dy
      if a>=0 and a<W and b>=0 and b<H and s[1+a+W*b]>=4 then n=n+1 end
    end
  end
  board[i]=n==0 and 32 or n+48
  return n
end
local function open(i)
  local todo=queue
  todo[1]=i
  s[i]=1
  local first,last=1,1
  while first<=last do
    local j=todo[first]; first=first+1
    if reveal(j)==0 then
      local x,y=(j-1)%W,(j-1)//W
      for dy=-1,1 do
        for dx=-1,1 do
          local a,b=x+dx,y+dy
          local id=1+a+W*b
          if a>=0 and a<W and b>=0 and b<H and s[id]==0 then
            s[id]=1; last=last+1; todo[last]=id
          end
        end
      end
    end
  end
end
-- Loads the board of the current level, or starts one when it makes no sense.
local function load()
  mines=MINES[save[1]+1]
  local found=0
  for i=1,STATE do s[i]=save[BOARDS+STATE*save[1]+i] end
  local good=s[SEED]>0
  for i=1,N do
    board[i]=-32
    if s[i]>=4 then found=found+1 end
    if s[i]>6 or s[i]==3 or s[i]==5 or (s[PLANTED]==0 and s[i]==1) then good=false end
  end
  if not good or found~=mines*s[PLANTED] or s[PLANTED]>1 or s[FLAG]>1 or s[STATE]>2 then reset(1) end
end
local NAMES={"Easy","Medium","Hard"}
local function menu()
  local text=""
  for i=0,2 do
    text=text..(i>0 and "|" or "")..(save[1]==i and "*" or "")..NAMES[i+1]
  end
  return text
end
return function(k,saved,_,passed)
  -- Squares past 100 have keys from 131.
  local cell=k>0 and k<101 and k or k>130 and k-30
  -- After the boards: per level, two bytes for the time of the board and two for the best.
  local changed=k==101 and s[STATE]>0
  local running=k>0 and (k<121 or cell) and s[PLANTED]==1 and s[STATE]==0
  if k==0 then
    for i=1,1024 do save[i]=saved(i) end
    if save[1]>2 then save[1]=0 end
    load()
  elseif k>120 and not cell then
    if k<124 and k-121~=save[1] then save[1]=k-121; load() end
  elseif s[STATE]>0 then
    if k==101 then reset(s[SEED]%255+1) end
  elseif k==101 then s[FLAG]=0
  elseif k==102 then s[FLAG]=1
  elseif cell then
    if s[FLAG]==1 then
      if s[cell]%4==2 then s[cell]=s[cell]-2
      elseif s[cell]%4==0 and flags()<mines then s[cell]=s[cell]+2 end
    elseif s[cell]%4==0 then
      if s[PLANTED]==0 then plant(cell) end
      if s[cell]>=4 then s[STATE]=1 else open(cell) end
    elseif s[cell]==1 and board[cell]>48 and flags(cell)==board[cell]-48 then
      for i=1,N do
        if near(cell,i) and s[i]%4==0 then
          if s[i]>=4 then s[STATE]=1; break end
          open(i)
        end
      end
    end
  end
  local at=BOARDS+1+3*STATE+4*save[1]
  local time,best=save[at]+256*save[at+1],save[at+2]+256*save[at+3]
  if running then time=time+passed<65535 and time+passed or 65535 end
  if s[PLANTED]==0 then time=0 end
  local flags,opened=0,0
  for i=1,N do
    if s[i]==1 then
      if board[i]<0 then reveal(i) end
      opened=opened+1
    elseif s[i]%4==2 then flags=flags+1;board[i]=-70
    else board[i]=-32 end
    if s[STATE]==1 and s[i]>=4 then board[i]=42 end
  end
  if s[STATE]==0 and opened==N-mines then s[STATE]=2 end
  for i=1,STATE do save[BOARDS+STATE*save[1]+i]=s[i] end
  if flags>mines then flags=mines end
  local msg=mines-flags..(mines-flags==1 and " mine" or " mines")
  if s[STATE]==1 then msg="Mine hit" end
  if s[STATE]==2 then
    if best==0 or time<best then best=time end
    msg="Won  "..clock(time)..(time==best and "" or "   Best "..clock(best))
  end
  save[at]=time%256; save[at+1]=time//256; save[at+2]=best%256; save[at+3]=best//256
  return msg,s[STATE]>0 and "*New game" or s[FLAG]==1 and "Dig|*Flag" or "*Dig|Flag",board,save,nil,
    menu(),changed
end,{columns=W,rows=H,box=0}
