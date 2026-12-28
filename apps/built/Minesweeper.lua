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
-- One board of 85 bytes per level is saved, after the level.
local s,board,queue,save={},{},{},{}
local MINES={10,14,18}
local mines=10
local function clock(t)
  local m,s=t//60%60,t%60
  return (t<3600 and "" or t//3600 ..(m<10 and ":0" or ":"))..m..(s<10 and ":0" or ":")..s
end
local function reset(seed)
  for i=1,85 do s[i]=0 end
  for i=1,81 do board[i]=-32 end
  s[82]=seed
end
local function near(i,j)
  local dx=(i-1)%9-(j-1)%9
  local dy=(i-1)//9-(j-1)//9
  return dx>=-1 and dx<=1 and dy>=-1 and dy<=1
end
local function flags(around)
  local n=0
  for i=1,81 do
    if s[i]%4==2 and (not around or near(i,around)) then n=n+1 end
  end
  return n
end
local function plant(first)
  local seed=s[82]*83+first
  local n=0
  -- A shuffled list guarantees termination and a clear first neighborhood.
  local pool=queue
  for i=1,81 do
    if not near(i,first) then n=n+1; pool[n]=i end
  end
  for _=1,mines do
    seed=(seed*25173+13849)%65536
    local j=seed%n+1
    s[pool[j]]=s[pool[j]]+4
    pool[j]=pool[n]; n=n-1
  end
  s[83]=1
end
-- Open cells keep their clue in the display grid until the next board.
local function reveal(i)
  local n=0
  local x,y=(i-1)%9,(i-1)//9
  for dy=-1,1 do
    for dx=-1,1 do
      local a,b=x+dx,y+dy
      if a>=0 and a<9 and b>=0 and b<9 and s[1+a+9*b]>=4 then n=n+1 end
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
      local x,y=(j-1)%9,(j-1)//9
      for dy=-1,1 do
        for dx=-1,1 do
          local a,b=x+dx,y+dy
          local id=1+a+9*b
          if a>=0 and a<9 and b>=0 and b<9 and s[id]==0 then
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
  for i=1,85 do s[i]=save[1+85*save[1]+i] end
  local good=s[82]>0
  for i=1,81 do
    board[i]=-32
    if s[i]>=4 then found=found+1 end
    if s[i]>6 or s[i]==3 or s[i]==5 or (s[83]==0 and s[i]==1) then good=false end
  end
  if not good or found~=mines*s[83] or s[83]>1 or s[84]>1 or s[85]>2 then reset(1) end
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
  -- After the boards: per level, two bytes for the time of the board and two for the best.
  local changed=k==101 and s[85]>0
  local running=k>0 and k<121 and s[83]==1 and s[85]==0
  if k==0 then
    for i=1,512 do save[i]=saved(i) end
    if save[1]>2 then save[1]=0 end
    load()
  elseif k>120 then
    if k<124 and k-121~=save[1] then save[1]=k-121; load() end
  elseif s[85]>0 then
    if k==101 then reset(s[82]%255+1) end
  elseif k==101 then s[84]=0
  elseif k==102 then s[84]=1
  elseif k<=81 then
    if s[84]==1 then
      if s[k]%4==2 then s[k]=s[k]-2
      elseif s[k]%4==0 and flags()<mines then s[k]=s[k]+2 end
    elseif s[k]%4==0 then
      if s[83]==0 then plant(k) end
      if s[k]>=4 then s[85]=1 else open(k) end
    elseif s[k]==1 and board[k]>48 and flags(k)==board[k]-48 then
      for i=1,81 do
        if near(k,i) and s[i]%4==0 then
          if s[i]>=4 then s[85]=1; break end
          open(i)
        end
      end
    end
  end
  local at=257+4*save[1]
  local time,best=save[at]+256*save[at+1],save[at+2]+256*save[at+3]
  if running then time=time+passed<65535 and time+passed or 65535 end
  if s[83]==0 then time=0 end
  local flags,opened=0,0
  for i=1,81 do
    if s[i]==1 then
      if board[i]<0 then reveal(i) end
      opened=opened+1
    elseif s[i]%4==2 then flags=flags+1;board[i]=-70
    else board[i]=-32 end
    if s[85]==1 and s[i]>=4 then board[i]=42 end
  end
  if s[85]==0 and opened==81-mines then s[85]=2 end
  for i=1,85 do save[1+85*save[1]+i]=s[i] end
  if flags>mines then flags=mines end
  local msg=mines-flags..(mines-flags==1 and " mine" or " mines")
  if s[85]==1 then msg="Mine hit" end
  if s[85]==2 then
    if best==0 or time<best then best=time end
    msg="Won  "..clock(time)..(time==best and "" or "   Best "..clock(best))
  end
  save[at]=time%256; save[at+1]=time//256; save[at+2]=best%256; save[at+3]=best//256
  return msg,s[85]>0 and "*New game" or s[84]==1 and "Dig|*Flag" or "*Dig|Flag",board,save,nil,
    menu(),changed
end,{box=0}
