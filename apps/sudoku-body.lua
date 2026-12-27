-- Each record is a grid: 1-9 for a given digit, a-i for the answer of a blank.
local COUNT=PER_LEVEL
-- Saved: the level and whether notes are on, then for each level the grid number and
-- two bytes per square, holding a digit as 512+digit or a bit per note. Then the times.
local s,board,notes,answer,given={},{},{},{},{}
local base,sel,solved,ask,time=0,0,false,0,0
local function get(i) return s[base+1+2*i]+256*s[base+2+2*i] end
local function put(i,v) s[base+1+2*i]=v%256; s[base+2+2*i]=v//256 end
local function number() return s[base+1]+256*s[base+2] end
local function digit(i)
  local v=given[i] and answer[i]+512 or get(i)
  return v>512 and v-512 or 0
end
local function clock(t)
  local m,s=t//60%60,t%60
  return (t<3600 and "" or t//3600 ..(m<10 and ":0" or ":"))..m..(s<10 and ":0" or ":")..s
end
-- Two bytes for the time of the board, then two for the best time of the level.
local function seconds(at) return s[at]+256*s[at+1] end
local function keep(at,t) s[at]=t%256; s[at+1]=t//256 end
local function open(read,step)
  base=2+164*s[1]
  time=495+4*s[1]
  local n=number()+step
  if step==0 and (n<1 or n>COUNT) then n=1; step=1
  elseif n<1 then n=COUNT
  elseif n>COUNT then n=1 end
  if step~=0 then keep(time,0) end
  s[base+1]=n%256; s[base+2]=n//256
  sel=0
  for i=1,81 do
    local c=read(COUNT*s[1]+n,i)
    given[i]=c<58
    answer[i]=c<58 and c-48 or c-96
    if step~=0 or given[i] or get(i)>521 then put(i,0) end
  end
end
local function peer(i,j)
  i=i-1; j=j-1
  return i//9==j//9 or i%9==j%9 or (i//27==j//27 and i%9//3==j%9//3)
end
local function enter(d)
  local v=get(sel)
  if s[2]==1 then
    if v>512 then v=0 end
    put(sel,v~(1<<(d-1)))
  elseif v==512+d then put(sel,0)
  else
    put(sel,512+d)
    -- A placed digit clears its notes from the row, column and box.
    for i=1,81 do
      local w=get(i)
      if w<512 and peer(i,sel) then put(i,w&~(1<<(d-1))) end
    end
  end
end
local NAMES={"Easy","Medium","Hard"}
local function menu()
  local text=""
  for i=0,2 do
    text=text..(i>0 and "|" or "")..(s[1]==i and "*" or "")..NAMES[i+1]
  end
  return text
end
-- Whether leaving this grid would lose work.
local function started()
  for i=1,81 do if get(i)>0 then return true end end
end
return function(k,saved,read,passed)
  local checked=false
  local asked=ask
  ask=0
  if k>0 and k<121 and not solved then keep(time,seconds(time)+passed<65535 and seconds(time)+passed or 65535) end
  if k==0 then
    for i=1,512 do s[i]=saved(i) end
    if s[1]>2 then s[1]=0 end
    if s[2]>1 then s[2]=0 end
    open(read,0)
  elseif k>120 then
    if k<124 and k-121~=s[1] then s[1]=k-121; open(read,0) end
  elseif solved then
    if k==101 then open(read,1) end
  elseif k<=81 then sel=(given[k] or sel==k) and 0 or k
  elseif k<=109 then
    if sel>0 then enter(k-100) end
  elseif k==110 or k==113 then
    if asked~=k and started() then ask=k else open(read,k-111<0 and -1 or 1) end
  elseif k==111 then s[2]=1-s[2]
  elseif k==112 then checked=true end
  local wrong,right=0,0
  for i=1,81 do
    local d=digit(i)
    if d==answer[i] then right=right+1 elseif d>0 then wrong=wrong+1 end
    notes[i]=d==0 and get(i) or 0
    -- 1-9 are bold digits, for the given ones.
    board[i]=given[i] and d or d>0 and 48+d or 32
    if checked and d>0 and d~=answer[i] then board[i]=33 end
  end
  solved=right==81
  if solved then sel=0 end
  if sel>0 then board[sel]=-board[sel] end
  -- Mistakes show on the board, so only their absence needs words.
  local msg=checked and wrong==0 and "No mistakes" or ask>0 and "Clear this board?" or ""
  if solved then
    local t,best=seconds(time),seconds(time+2)
    if best==0 or t<best then best=t; keep(time+2,t) end
    msg=clock(t)..(t==best and "" or "   Best "..clock(best))
  end
  return msg,solved and "*Next" or "123456789/"..(ask==110 and "*<|" or "<|")..(s[2]==1 and "*" or "").."Notes|Check|"..(ask==113 and "*>" or ">"),
    board,s,notes,menu()
end,{notes=true}
