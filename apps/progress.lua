-- After byte DONE: 63 bytes per level with a bit for each solved puzzle.
local tally={}
local function place(level,n) return DONE+63*level+(n+7)//8,1<<(n-1)%8 end
local function isSolved(level,n)
  local i,bit=place(level,n)
  return s[i]&bit~=0
end
local function mark(level,n)
  local i,bit=place(level,n)
  if s[i]&bit==0 then s[i]=s[i]|bit; tally[level]=tally[level]+1 end
end
local function nextPuzzle(n)
  local level=s[1]
  local size=last(level)
  if tally[level]<size then
    for offset=1,size-1 do
      local p=(n+offset-1)%size+1
      if not isSolved(level,p) then return p end
    end
  end
  return n%size+1
end
local function count()
  for level=0,#NAMES-1 do
    local total=0
    for i=DONE+63*level+1,DONE+63*level+63 do
      local v=s[i]
      while v>0 do v=v&(v-1); total=total+1 end
    end
    tally[level]=total<last(level) and total or last(level)
  end
end
-- top is a row of the app's own above the levels; other then tells whether that row is the current one.
local function menu(top,other)
  local text=top or ""
  for i=0,#NAMES-1 do
    text=text..(text=="" and "" or "|")..(s[1]==i and not other and "*" or "")..NAMES[i+1]..":"..tally[i].." of "..last(i)
  end
  return text
end
