-- Each record is a picture: 100 squares as 25 hex digits, then its name.
-- The first level has PICTURES records, the others PER_LEVEL.
local COUNT={PICTURES,PER_LEVEL,PER_LEVEL,PER_LEVEL}
-- Saved: the level and whether Mark is on, then for each level the picture number and
-- two bits per square: blank (0), filled (1) or marked empty (2). Then two bytes of time per level.
local s,fill,cells,board,clues={},{},{},{},{}
local base,total,done,ask,time=0,0,false,0,0
local function number() return s[base+1]+256*s[base+2] end
local function row() return (s[1]>0 and COUNT[1]+COUNT[2]*(s[1]-1) or 0)+number() end
local function clock(t)
  local m,s=t//60%60,t%60
  return (t<3600 and "" or t//3600 ..(m<10 and ":0" or ":"))..m..(s<10 and ":0" or ":")..s
end
local function open(read,step)
  base=2+27*s[1]
  time=111+2*s[1]
  local n=number()+step
  local last=COUNT[s[1]+1]
  if step==0 and (n<1 or n>last) then n=1; step=1
  elseif n<1 then n=last
  elseif n>last then n=1 end
  if step~=0 then s[time]=0; s[time+1]=0 end
  s[base+1]=n%256; s[base+2]=n//256
  total=0
  for i=1,100 do
    if i%4==1 then
      if step~=0 then s[base+3+i//4]=0 end
    end
    local c=read(row(),1+(i-1)//4)
    c=c<58 and c-48 or c-87
    fill[i]=c>>(3-(i-1)%4)&1
    total=total+fill[i]
    local v=s[base+3+(i-1)//4]>>(2*((i-1)%4))&3
    cells[i]=v<3 and v or 0
  end
  for line=1,20 do
    local text,run="",0
    for i=1,11 do
      local at=line<11 and (i-1)*10+line or (line-11)*10+i
      if i<11 and fill[at]==1 then run=run+1
      elseif run>0 then text=text..(text=="" and "" or " ")..run; run=0 end
    end
    clues[line]=text=="" and "0" or text
  end
end
local NAMES={"Pictures","Easy","Medium","Hard"}
local function menu()
  local text=""
  for i=0,3 do
    text=text..(i>0 and "|" or "")..(s[1]==i and "*" or "")..NAMES[i+1]
  end
  return text
end
-- Whether leaving this board would lose work.
local function started()
  for i=1,100 do if cells[i]>0 then return true end end
end
return function(k,saved,read,passed)
  local asked=ask
  ask=0
  if k>0 and k<121 and not done then
    local t=s[time]+256*s[time+1]+passed
    if t>65535 then t=65535 end
    s[time]=t%256; s[time+1]=t//256
  end
  if k==0 then
    for i=1,512 do s[i]=saved(i) end
    if s[1]>3 then s[1]=0 end
    if s[2]>1 then s[2]=0 end
    open(read,0)
  elseif k>120 then
    if k<125 and k-121~=s[1] then s[1]=k-121; open(read,0) end
  elseif done then
    if k==101 then open(read,1) end
  elseif k==101 then s[2]=0
  elseif k==102 then s[2]=1
  elseif k==103 or k==105 then
    if asked~=k and started() then ask=k else open(read,k-104) end
  elseif k<=100 then
    local want=s[2]+1
    cells[k]=cells[k]==want and 0 or want
  end
  local checked=k==104 and not done
  local right,wrong,extra=0,0,0
  for i=1,100 do
    local v=cells[i]
    local bad=v==1 and fill[i]==0 or v==2 and fill[i]==1
    if bad then wrong=wrong+1 end
    if v==1 then
      if fill[i]==1 then right=right+1 else extra=extra+1 end
    end
    board[i]=v==1 and -32 or v==2 and 120 or 32
    if checked and bad then board[i]=v==1 and -33 or 33 end
    local at,shift=base+3+(i-1)//4,2*((i-1)%4)
    s[at]=s[at]&~(3<<shift)|v<<shift
  end
  -- Mistakes show on the board, so only their absence needs words.
  local msg=checked and wrong==0 and "No mistakes" or ask>0 and "Clear this board?" or ""
  done=right==total and extra==0
  if done then
    msg=read(row(),26,37)
    msg=msg..(msg=="" and "" or "   ")..clock(s[time]+256*s[time+1])
    for i=1,100 do if cells[i]==2 then board[i]=32 end end
  end
  return msg,done and "*Next" or (s[2]==1 and "Fill|*Mark/" or "*Fill|Mark/")..(ask==103 and "*<|Check|" or "<|Check|")..(ask==105 and "*>" or ">"),board,s,clues,menu()
end,{columns=10,rows=10,box=5,clues=true}
