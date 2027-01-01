-- icon
-- ########################
-- #......................#
-- #......................#
-- #......###.....###.....#
-- #......###.....###.....#
-- #......###.....###.....#
-- #......................#
-- #..###.###.###.###.###.#
-- #..###.###.###.###.###.#
-- #..###.###.###.###.###.#
-- #......................#
-- #..###.###.###.###.###.#
-- #..###.###.###.###.###.#
-- #..###.###.###.###.###.#
-- #......................#
-- #......###.###.###.....#
-- #......###.###.###.....#
-- #......###.###.###.....#
-- #......................#
-- #..........###.........#
-- #..........###.........#
-- #..........###.........#
-- #......................#
-- ########################
-- Each record is a picture: 100 squares as 25 hex digits, then its name.
-- The first level has 39 records, the others 300.
local COUNT={39,300,300,300}
-- Saved: the level and whether Mark is on, then for each level the picture number and
-- two bits per square: blank (0), filled (1) or marked empty (2). Then two bytes of time per level
-- and the progress.
local s,fill,cells,board,clues={},{},{},{},{}
local base,total,done,ask,time=0,0,false,0,0
local DONE=512
local NAMES={"Pictures","Easy","Medium","Hard"}
local function last(level) return COUNT[level+1] end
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
  local last=last(s[1])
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
    for i=1,1024 do s[i]=saved(i) end
    if s[1]>3 then s[1]=0 end
    if s[2]>1 then s[2]=0 end
    count()
    open(read,0)
  elseif k>120 then
    if k<125 and k-121~=s[1] then s[1]=k-121; open(read,0) end
  elseif done then
    if k==101 then open(read,nextPuzzle(number())-number()) end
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
    mark(s[1],number())
    msg=read(row(),26,37)
    msg=msg..(msg=="" and "" or "   ")..clock(s[time]+256*s[time+1])
    for i=1,100 do if cells[i]==2 then board[i]=32 end end
  end
  return msg,done and "*Next" or (s[2]==1 and "Fill|*Mark/" or "*Fill|Mark/")..(ask==103 and "*<|Check|" or "<|Check|")..(ask==105 and "*>" or ">"),board,s,clues,menu()
end,{columns=10,rows=10,box=5,clues=true}
-- data
00231ccf7bfffffffc00fffffCrown       
040180701e07c10ffdfe3f000Boat        
003f8ffbfbfe7fbffbf87c000Mug         
000797f77ffffff7f47900000Fish        
1e0fc6f3fbfffff1e0781e0fcMushroom    
0c0783f0fc3f1fe7fbff0c030Bell        
1c1ac5d1ac1c0206b0f808020Flower      
1e0783f0781e1fededfe7f8fcSnowman     
000783f0fc3f0fc003ffffc00Hat         
00186f3fff7f9fefffcf61800Bone        
1e0cc21084fffcff3fefffdfeLock        
330cc330fc7f97a7f9ce3f1feRabbit      
1e0fc739fe7f8fc1e07800078Light bulb  
000fc7fbffdfffebfaceb38ceElephant    
0c0783f1feffdfe649926799eHouse       
80703fffff9e679fffcf7f8fcCat         
0c0783f1fe3f1feffc300c078Tree        
3c198421983c0601807818078Key         
0603073bfffffffffdfe7f8ccApple       
040300c0101e0781e0787f8fcCandle      
1e1fe7fb33ccffffffffdee31Ghost       
3f1feffe318c7cf7f8fc2d0b4Skull       
0c0301e0fcfffff0c0303f078Plane       
1e0fc7f9fe7f8b43f0781e030Ice cream   
001cefffffffdfe3f0780c000Heart       
381f06f9f0380f17fdff7f8fcDuck        
1c0f8ee0f81f87f1f83c04038Bird        
603c1b87e33f8fe3f8c6208c3Dog         
01c06030187e3e8f63fcfe1e0Guitar      
01402009f2ff37ffffff7f800Whale       
0c0fc2d0fc0c3ffbf6fd331ceRobot       
0c033ccf33cfff00c0303f078Cactus      
1e0fc2d0cc7fb87a14843f1cePenguin     
000783f1fe7f7ffffd8c63000Turtle      
0c0301e3ff7f8fc3f1ce61b03Star        
0781b07e1c8fb78ff1f836088Dinosaur    
0007825112fffffffd8661800Car         
1e0f0781c0701c0780f21f81cMoon        
01c3f1f8f67b9de6f17840200Leaf        
f3cccb3484e1e85fff87e1fcf            
fffffbf4fc12000c0ffffffff            
333ffe1f4b3f3337fbcfedfb7            
003b7c0ffffffffe1f87c0d86            
edd8600000000000c1cefffb7            
ccfb752b33defcfbf73361bff            
3f0fc0034b7fbff3f0fcfffff            
ccfff8c6cd6db7bffe31defb7            
f3fff7fbfffff87000000c030            
ded02528007f9fe92532925fe            
52830ffefd52b7b73b7b5e94a            
bf787dec48ede792d34bbf7cf            
00078dec78dec784cb7bffefd            
ede0180400000fcbf7fffffff            
bf7b71e37b619fe7fb7bd2fb7            
fffff7fbff52b875294ae1efd            
fff7bffefd00048dee79fff7b            
f3efd3f249e1f7bc0efdedfb7            
edf7bf3ffffff7b0c03000000            
00000000303f0fc7fbfffffb7            
fffcffff33c0f0380787e1fff            
f3fcfd2ffffffcfe1f8700000            
bf4001e2fdbf7ff739fef3fff            
fffcfffc78ffc78fffb700000            
fff4b40800003b7defff1e048            
edf87c0f038c7fffffff8c6fd            
80631bf400000003f3fffffff            
ffecd00000bf6798c733fffff            
edf03c0f0380400e1f87e1fcf            
def33def7b7fafdfff3300000            
3f0fc1e3b773bb7ffe49eddce            
edf87e1fcfe1f87c0d4a5e9fe            
bf60100231bf7ffdef338c77b            
ffdb6edecdb37ffede799274b            
80601defff7fbff6da85f3fcf            
ded7a5e932dec48defff2d387            
ffdfe9e7ff1e3030000000000            
def3380703e1fb7ccc785e9fe            
fffb7e1e01807fffffcf73bcf            
f3fcfd2c0000303f3dfe9e7ff            
00000000ccf3fcff3f87fffff            
fffb7e1f87e1f03cce79def7b            
bf6fd9e7b7e1f03a1787fffff            
7fbff1e3fff3f87c0f038077b            
fff87e1f03fffff00303c0fb7            
3f3cfffe31ffefd0c285bf7cf            
def7b8c400000001e17afffff            
ffe31dedb6c0dceffc0000387            
00000c0fcfffefda17cfe1fcf            
000001e3ffffffff3fcff3fff            
7fbffe1f4bf3efdc0fcfedc48            
619fe618cceddfe6dafd5eafd            
ffdfe3f3fffffff000000c030            
fffcff3e01bf6fd3f0783f0fc            
7fb7bffefdbf6fdbf4fc1e030            
edf33bf7cf7f97abf5b62d3b7            
0000000000120cc7f9fe7f9fe            
12078ffffffffff1e2fd40902            
e1fb7edfcfffd323f0fc3f0fc            
000001e0cc7f8787f87833000            
7fb331e37b5e9fe73b03e1d7a            
ffdfefffcfccf030c0781e000            
0023180703a17cff3e31f3fff            
7fbcfbf43021000b377b5ebff            
d2ffffff03ccdfe7fb7b92679            
bf5b6b377b73a85123ff4c8fc            
210485e9fe9e7cfe1fcfffc78            
1e2fdffdfe7f8781e0fc3f078            
73986f3f87f3fcfe1fcf3f1fe            
f3fcfc0f03806fd0c00000000            
f3fcfb34cc3f0fc7f878ffc84            
e1e01ffecd4cb7b2d3ff6d94a            
c0e018040000000f3ffffffff            
3334beddfe528480c1b6f3fff            
80400c0f03ccf33defffffdfe            
3f231b36cdd2db6121b6fffff            
ffffffffcf7f8fc1e07880601            
b37ff1e30352b339e77b73b7b            
dee31ccf7bdef7bdef877f878            
ffdfe8c4309e631bf601e1f03            
7fbffffc3000279f3fb70c030            
3f3ff1e37b00000000780c030            
213ffdef7b80703fff7b3f17a            
f3fcf00000000481e0781e0fc            
fffff8c679fffffbf63100030            
ccf33ffe311e0781e0303f1fe            
e1d4ae1cfcdedb6d2f4bb3502            
1e2fd3f00000000213cffffff            
618845ebcfedfcf52a49ffe01            
e1f87c0f7bf3c308c478f3f87            
739fed2dfeede799e6cdc0fff            
619fe738b46da01edd320c1fe            
9e47800000defff7fa315e932            
f3cfcffefd00249f3c003f3cf            
edfcfd2cfc924ccffcfcf3c78            
fff03c0f03e1f03f3ffff3d86            
fffff3f2fd409864c932ccfb7            
738cc1e078331cebf57a1e078            
bf703ccf03f3f4bf3f87c0f33            
0c030e1f87bf631bf7ffbf631            
edf87ffe011e078bf6fdbf4fc            
9277bbf7ffb35fe5ebb7ccf4b            
8c679fff87f3fcff3fff1e030            
f3fffffcfc1e078002018c7ff            
9e787e1dcebf5fef3f03c0f03            
c0c0000000000ccdefcffffcf            
c0f338c400c0f03c0f87ffdfe            
bf4848c7ffdef7b61a31b37cf            
d2fb71e10280787fffcfc0fff            
52bcf3f37bfffb752986f3dfe            
def7b9e7ffbf4fc0c0785eb7b            
0003000030c0f87f3ffffffff            
0c3332d3fff3efdbf7cf000cc            
7f8783f078ffffffff0333048            
fffff3f1ce003b78c7ff1e078            
000001e37bfffcffffcf3f0fc            
fffcf00000333cf739fef3dce            
ffe796d986fff7b333cf80679            
21303edcfc002cd739b6a14cc            
c0f03528000000080586f3fcf            
738fce1ffff3c48000ccf3dce            
1e078120fc7fbffdefff529fe            
123877fb7bdedfe4ca319e7b7            
212fd924b4ffd86e1c84bf7b7            
fffffded027f8843f1cefffcf            
00000c0f03c0f030c17afffff            
8c5fecce49ffdceeddb6ffc48            
c0fffded7a618b4e1c84dedfe            
9278752b87f3fcf2120180703            
e1ccce1f33edf3340902f3f7b            
3f0fc3f2fd0c0483f3cf7fbcf            
73afdd2e85ded4a52bff123b7            
7f9fe7f8fc1e0781e37bccfff            
d2cccdecfcb35327f9ce73bff            
edf8761b8740a3173a31c0f03            
80787e1ffff3dfeccdfe73bcf            
6180000000c0efdffdfe7fbff            
6dbcfbf5cee1cfcd2e0173bff            
edefddec486dbb77393273902            
ffe79000000000080484ffdfe            
0c279123ffede49ffe79001ce            
c0f33bf6fd1e000ccfb79e478            
edd7a1234b927ffedfcf73acd            
1e048defff738486d9ce7fb4b            
dee7900201fffff7fbff7f848            
21000d2f87fff03f3e85ffcb4            
edd321e0781e1fe4c830deefd            
c0fb77f9ce2d0fcffd02bf5fe            
f3f03409323f17ae1fcf7fbff            
ffdfeb3448fffffbf448eddce            
738cc0000000387d2f7b7fbff            
fff7b120fc1e3fffffb79e4fc            
d2ccc7f9fedecccfffb733084            
f3f03f3e31def7bffd4a739fe            
7facd7fb03123b7f3f335e9fe            
f3fcf21084b37b7edfffbf6fd            
0004800000000fc7f8fc3f1fe            
ffc0080733fffffffcfc7f9fe            
7fbb752afd73902defb773b33            
00201f3f4b807cfe1ffffffff            
ffd8661b7b73986e1dfe8c5b6            
3f285e1fb73f3b75ea49213ff            
8c5fe7fb87ffd7af3cccede31            
f3fcf40800333fffff7bfff7b            
7fb33f3dcebf733f3efdf3d32            
7f8fc1e000bf7cf7f97adef03            
ffdcecccfc0c279b36fd739fe            
73bcffff7bbf40000000331ce            
ffcfc7f848c0c00fffff9e430            
f3fffffffff3d860c03000084            
805b6edc78bf679dec7852bb7            
f3f87e1f03333b7000002d0fc            
3f0fc3f000a1703fffffede31            
5e97a0c1ce7fb4b73afd61848            
dee317f848d2fb7d2fcf2d249            
edcb47f9b6ccefd8c7ffc0f33            
1e17afffffffc30f3f87e1e85            
fff03cccb45eb4bbf74bbf4fc            
00303804781e3ffdefffedf33            
7fbb75eb4b7397ab35fe1e34b            
f3fcf73bcf333cf333872d0fc            
ffffffff7bbf54a1e0000c000            
e1e0161afdffd8640800cce79            
33078926855eb7b4c9fed2dce            
0000000303e1f87fffff0c231            
ffd4a9e5ce9e6fdc0e85c0e01            
f3db6c0ccc739fea174bf3d4a            
e1d86d2dfef3dfe33102bf6fd            
b36fd619feffdfe52b03f3d02            
f3db6bf4484097affd867fb33            
f3efda15862137b3f37bc0c30            
3f0fc3f0781e1fefffff739fe            
f3fb7e1fcff3dce330cc3f0fc            
00000211ce6d8fc000fc73bff            
e1ecddefcfccd7a52b7b4c830            
000cc000000c0783f0fc7f8fc            
7f8b4d2f33def33ccc30bf77b            
f3fcff3f4be1fb7fffcf33000            
00000defcff3e850000040b4b            
3f0fc80733deefd1e3ffb34fc            
ffd4a7fb035e80061b878c7b7            
738fc7f9fe00000f3f8780400            
5eacdf3ccc7f878a17ffccecd            
1e0300c030fff7bdec78bf7ff            
c0dcea17b7e1f87ffecd7f9fe            
ffefddefffffefd00000b34fc            
a174bbf601b37b7d2fb7bf5b6            
e1f87e1d7accd0200333fffff            
a148400186defb7fff87ffdce            
7fbfff3fff40a0173b87ffc00            
1e0fcbf77b1e3fffffff80400            
ccf03bf6fd1e102c0f03fff7b            
fffcf52b33edd3261b33bf7b7            
1e0781e37b210ccfffff2d0b4            
40bcfc0ffffffff7380000000            
2d1fef3ffff3f0361bcfe1fff            
00000fffffffe31e1f33ccfcf            
fff7bcce79e1dfef3ccc00000            
1e0fc3f084a1787fff7bdef7b            
e1f034097a8c57a7394a1e3ff            
bf54a8c7031e279def037fb03            
1e3fffffff3f0781e0000c000            
fff87e1c001e03000303fffff            
80703e1fffe1c30f3ffffffff            
3f17affdce618781e3cff3fcf            
120787fbfff3f4b331febf7ff            
7fafdbf6853f0301e387edf7b            
804003f0fcbf6fdd2fffe1f4b            
bf77b9e54a7fafdccc002d0fc            
5e8fcffc78e1d02f3fb7fffff            
defffffffffffcf80601331ce            
edfff8c7ffc0e79c0d86ffe31            
1e2fd7fbcf7380012387f3fff            
bf7870c3b7925fefffff33186            
7fafd3f2791e37bc0f4bf3fcf            
fffff3f078120fc3f1fe7f9fe            
d2fffedcb4bf4fcffcfc1e1fe            
c0f03f3efd3f23100303a17cf            
1e37bfffffe1fff1e03080787            
ccefd73b7b61878f3f33bf6cd            
b37cff3ffffff4b805325eb7b            
8c4302d0fc7fbffdefff9e5fe            
52b33331fe5eacdf3d86d2fff            
def4bb37b77fbcf73a49d2e79            
ffefdedfcf8c4ccffdb61e000            
9e7ff8c631edffff3f8712303            
b3679bf7cf8c4847fb7beddfe            
739cea17ffd2e491e0cc2d37b            
1e0fcfff4bdec783f1feedfcf            
d2e49edd7a8c5ce8c7ff12048            
e1d02e1f87fffff7fbff3f030            
cce31defb7defff1e34be1f87            
e1ccc1e0fc3f3ff7fb7bdefb7            
b3703ccf7bccd86def4bf3db6            
6da852d3cfffc30edfcffff7b            
408fcedf03edefd73afd2d333            
fffcf80601bf5fe1e0fc7fbcf            
1e0787fb7bfffffffe79c0f33            
fffffccc0000285edfb7bf601            
fffb7210841e0783f0cc3f000            
8c7b73f37b00000000005e878            
b3679ccdb6defb7331324cbb7            
edecdded32cce01edf3392478            
0c0303f3fffffffccfb78c5fe            
fffffffdfeffe8500000e1e01            
00201c0e01f3c004c8008c7ff            
0c0fc9e478926fdcce79bf478            
529025290200201c0ffff3fcf            
fffff2d17afff7bccc000c000            
fffcff3fcff3f03c0d02739ce            
fffff73bcf61b8721084f3fff            
7f8fcbf6fd3f0780000080601            
2137b332fdffe496dbcf927cf            
80787fffffdec781e3cff3f87            
ccdb6e1efdd2fcfedd867f9fe            
7fbffbf7ffbf43080430e1efd            
f3fcfffd4a1e0308c77bdeefd            
1e03000201edfffffffffff87            
f3f87e1fcfe1e01edfffedd86            
0038761b87c0f03807338c631            
f3cfc3f333edefdb354abf733            
7fbff4c878000000c0001e078            
bf601000001e3fffffffffcfc            
12000cce31fffff3f1fef3f7b            
f3f876194af3f7b5eb4b33387            
7fbff52800f3c849e685b3631            
0c0008c787f3dcef3fcff3fcf            
c0d02c0fffe1f33e1ffffffff            
52bffbf4fc0c3ff7fafde1efd            
c0e01e1e01e1fcfffd7a00303            
739ce61bcff3d8600048529ce            
e1f87c0e49e1dceffffffff7b            
ccdfe4cafd4c8305eb03b3787            
7398600084b37fffff7bc0e01            
c0f7b40bcfdec0092430ffdb6            
dec780000000303e1f87ffdfe            
1e3ff3f1ce73b87f3f03e1f03            
1e00000030d2f7bc0dfe5e8fc            
ffd4ad2fff5eafd4cb331e14a            
ccfb74c8cc9e7b7330485ebb7            
3f1feffd4a00000000fc1e030            
73acd7facd92787d2f035e932            
b34b47fbcf7f902002018c679            
40bff2d084ffd020c0b46db7b            
8c679e1f8780787333ff3f3ff            
00084409fe7f9fe3f0fc330cc            
804303f3ff2d3cf3f3fffffb7            
3f0fc00303c0d02001cec0fb7            
e1e852d0cc52b4bf3e85f3fcf            
52bcfc0f875ebffb34485ebff            
def039e54ac0d863f1fe4cb4b            
5e986927b740acd7fa31738fc            
e1e852d0781e0fcfffffffc78            
120001e000c0f87e1d86c0fcf            
ffdfe0c0000c08400249fffff            
ffdce7f8781e2793f1fe73986            
f3f03defcfded3261bff7f878            
3f0fcbf7cf7f9fe1e3ff80703            
3f0fcede01ccfcfe1f87e1c84            
f3efd7fb03ffe319e4cc6d97a            
3f3ffd2f03e1f038c7b773b87            
def4b5e94a9e7878c733b3502            
c0c00a1703f3fcff3dce0017a            
d2c009274b003337f94ad2e49            
73b7bedd4acce85f3efdbf6fd            
5ea01f3f87e1c00a178780400            
f3fcff3fffcce318c4fc7f8fc            
6dafddee496d94a9e77bded7a            
ffffffffff9e4002d07800000            
bf787a15b65e932122fd52b4b            
b37ff121ceffc7880502d2ecd            
3f303ccdb6e1f4bd2d4adeecd            
6dbffded863f333ccefd9e733            
e1f8752a8561800bf43000387            
defffffdfe3f3b7e1fcf33030            
804301e0fc7fbff8c6319e679            
7f9fe1e0ccccfcfc0e01ccc00            
80733806852d1b6b34fcfff87            
f3cb4bf6859e7ff40a017f9fe            
12132ded32edfff9e679f3c84            
00084003cf807ffe1c001e078            
4cbb78067952b4b331ce9e400            
1e0fc528b4fffffc0fcfe1fb7            
edf870c0788c685e1f87ffdfe            
40800ffcb4807cf1e2fdffccc            
1e0781e1fe408000c030defff            
fffcfedc00e1db61e078330cc            
33000c0f4b806fdfffffdec78            
ffcfcf3cb4d2f4b6da31bf5b6            
000ccfffffbf6859e70300000            
8c4302d0fc3f0fc0c078fffff            
1e201cce01c0f87fffff7fb7b            
e1f87c0ffff3fcf528781e078            
40b4b9e679bf4781e303f3fcf            
0c0000c0780c37bf3f87c0f03            
fffff7fbcf3f387a170321333            
001ce8c4fcf3f87fffffffcfc            
ffdfe3f0781207800333c0f03            
d2db692649f3cb473a851e34b            
c0fff0c37b12048c0dcec0dce            
c0f03e1f03000fc3f0fc3f1fe            
5297a00000000cc7fbffbf601            
120cc00084528787fafd5eafd            
7394aa1703e1fcf33084210cc            
3f3cf3f37bffe797fbcf9e430            
000783f0fc7fbcf000781237b            
21132331fe212cdb37879e4cc            
5eb7b7fb336dafd807cf6d8fc            
ffdfebf679738cc8077bffcb4            
7fbffdefcffffcf738300c030            
0c07873bff7fb7b806319e430            
7f94abf478bf4cc73b4bdee01            
52bb7a154ac0e31fff871234b            
00000f3fcfc0f03408fc80703            
003b72d084ede01212852d2cd            
529feded3212030b377b4094a            
408b4eddfedec30c0e015294a            
12048529feccfffdee3100000            
a15ce6dafd40884b37ff1e3cf            
9e60180703bf7b7cce311e078            
00084211fe7fbfffffff80400            
a1586001026180061a85e1fcf            
5ebb7d2e799e4ccedc78ccf87            
3300000000e1f87fffffe1d86            
a157a7f9feffffff3f8761800            
7fb332137b9264973acd3f3b7            
def7bffe79c0f03e1cb400279            
f3fff926490c2cd003b7bf478            
bf57a1e0300020100201edf7b            
f3e317fb33a17cfdec0033084            
6dbcfccdfedee312137b2d0cc            
804000000073bffffc3061800            
1e0780c0ccbf4fc000000017a            
92400739ceedd8640bb77397a            
1217a73bff7fbff807337f9fe            
dec84edd7a1e000d2d7a9e685            
c0f03e1e85e1fff6d80000000            
001fe52b87333cfe1cb41e37b            
000b4333ffbf733ede011e0fc            
ffdfe1e078fffb7a148421231            
000fc6194a0017affdfefffcf            
1e3033317adef03bf5fef3ecd            
1e37b73a79738001e3cf92685            
0004873bcfffe01edf03c0f03            
73bffffcfc3f0848c40000084            
e1f03e1f87f3fcf4098612000            
f3fffbf43000303e1d7afffb7            
f3e79211ce7fafd7f93273986            
528fcd2d4a33048c0f7b529fe            
211ceffffffff7be1e85e1fcf            
8074bc0f4beddce7fbff1e048            
def4be1d7a80502b357a5eafd            
80679c0fcffff338c7b79e5fe            
7fbfff3f87f3e319e40000000            
40bcf3f1cebf679f3dfe3f1fe            
3f1fe7f8fcfffffbf4781e030            
2d0306db7bd2f87807b77fb7b            
0c2fdffd02ccc48edfcff3d4a            
211fefff034cbff5e932fffff            
e1f038c47880484a1685e1f87            
9e7b780787c0f03e1c3000078            
e1f33b37b7ccc002d084bf586            
7f9feffcb42120100000002cd            
ffffffff7b5e848408789e679            
fffffc0f87330cc738fc330cc            
1e00000102210fc3f0fc7fbff            
ccf7b7f87840800ffdcefffff            
f3f7b5e9cea157afff7b3f279            
a16fd332fd4ca01c0e0100000            
e1cb42117aedfcf7f8fcedfb7            
001feffd02e1d3252bb7bf74b            
c0f87c0fcffffff3f0cc33084            
bf7ffc0f87c0c00409ced2dce            
7f9326dbb7def3373932f3d7a            
9e5fedefb71e1ce529fe1e303            
2d0cc12000a17cffff87e1e01            
f3f8740b039e7cff3f4bc0f33            
f3ccc21084212857f8fc00000            
0c285ffdb6806cd000b43f3b7            
80400c0e010c2fdedcb46db87            
80484618ccb36fdfffffdef03            
dee79806010c0303f0781e0fc            
80733fffff409fe7fbcf73800            
1e0300c37bc0c48b35febf7cf            
f3fff1e030529ce40bcfa17b7            
3f1ce33000211fee1dfe213cf            
dee79ffe85e1d4a409fe3f084            
40932edc489e6496d9ceffc00            
0c201f3efda14480c279d2e49            
00201c0e01ccefdffc7800000            
ede79dee85eddfee1f4b123cf            
00000000001e0fcfffff7f9ce            
7f98673a859e4fcbf5feb37cf            
f3f03ccf87c0e85000fc3f078            
a17cfb35ce00000bf4fc61a01            
409b67f9869e7cf739320c333            
9e5b69e57af3efd0c0cc9e4b4            
1e3fffff030c000001fe9e733            
edcb4ffe4961b4bdec306d8fc            
e1fcf7fbffbf4b40c3cf210b4            
ffd02ccf4b9e733332fd40bcf            
0c0fc1e17a5e8fc1203000078            
00285bf4fc0c201c0f87e1fff            
73acd6db8733231f3fcf40a49            
40a01c0c000c333e1f87e1fcf            
7fb035e97aede016db7bffe85            
3f1fe7fb87c0f870000000000            
5e94a73848619ce0010233387            
926497fb4b7fb7b33279e1f33            
a157abf54a806fddef7beddb6            
e1fb7738fc3f0fc9e6310c030            
f3e85528cc7fa85ede79000fc            
7facd40bcf9267912186defff            
1e07840bcfe1ffffff4b40848            
0c0b40c14a1e14afffcffffff            
1e0fcfffcfe1f878060180400            
e1d7aa17ffc0f03d2dcea15ce            
00048739fe1e303c0fcfffdfe            
c0e79e1e797fbff61bffb3430            
e1f87f3cfcccd7a529ced2ccc            
61bcfffffffffb7f3d0200000            
c0f03e1f4be1f87e1fff738fc            
edfb73317a1e0cc120847f884            
61830def4bccd4a5ea79ffdce            
8c7fffffff3f2fd1e0cc00000            
bf7cfccfb7bf5ce61878bf7ff            
80601e1f87e1f33c0c8473bff            
a15fed2dce12048dee85d2e85            
f3fff3f0788c7873f3b76d902            
7394aeddb64c8fc61afd9e703            
2134bf3f87e1e313f1ce73884            
21285d2c4800303e1fcf52800            
33186e1efd0c279a17b740bff            
decb480679deecdd2d022d1b6            
4c878edd4adef036187880787            
6d9ce40acd61bcf92703806fd            
332792d3870c3cfeddb6f3cfc            
1e0cc80601806011e37bdef7b            
2127933279defffffc4861bcf            
40a49fff03ffdb66d8b48c4fc            
3f1fe1e37bfffffccf8721285            
00000000787f9fe5e87873b87            
3f1fe619ce7f8fc1e17a00387            
c0f87210fc3f1feffe31e1e01            
7fbffedcb4ffdfe926cdb3478            
fffcfdee01c0f4b2d2cd00285            
1e1862d2fd0c1b60c2fd924fc            
7fbff7f8783f0cc5ea01c0f87            
e1f87defb7b34480c37b409ce            
40848739fe9e631edefda1448            
8077b5eb4b2d34b7f8fc5e800            
bf6795297a332cd12084f3c78            
a14781e1fea174bedf338c77b            
1e0783f0fc3f084b34007397a            
fffb7fff032d0309e7fffff87            
0c33380649b3586f3d7ab3502            
1e0781e1fef3f4be1c782d000            
cccfc1e37b9e7cfd2f03529ce            
1e0fcbf7fff3d86c0c4800000            
bf4789e400619ce3f2fdbf57a            
1e249a17cf926017fa31ffcb4            
f3fb7c0f33804000c078bf4cc            
00084330fc3f2fde1c840c078            
925fe7fa31edf87b34fcffd02            
000000c201e1f87fffff73800            
9e74bdeecd210308c4fc1e37b            
edc487f8ccd2c84b36011e279            
3f3ffedfff5eb4b80631210fc            
3f078edc84e1e85c0d7ac0d02            
61a01ffc008c685edfcfd2c48            
c0f03d2d7a5e87812048000fc            
2d0786db872120173a31bf6cd            
0c0001e3035eb03e1f87e1f87            
bf4ccd2f3361800ccf33bf532            
6da857f94a000b46d83040bcf            
7f9fefff7b8c4300c2fdfffff            
fffcff3f03924780c0788c601            
925ce330005e9ceccc78a157a            
e1f877fa858c70333303c0f03            
7fbff3f00000303e1fff7f8fc            
528fc211b6925fe408b4edccc            
3f0b43f387c0c00529cee1dfe            
0c0304c830529fe738fc52902            
000481e0fcdefffccc3000201            
bf430ccefdf3cfc7f8cc3f303            
6da79dec842d249b377b73986            
f3f03e1f0340b87f3d7a1e078            
decb44cbb7d2e019e484f3d86            
5e87880601000781e201807b7            
40bcfedc785e8fc3f14accdfe            
bf77b21132409b6e1dcebf54a            
52a017397ad2ecdb37b7f3fb7            
edd7a0c0848c5fe4cbfff3e79            
4c8cceddfe92484fff0340afd            
3f0fc0c2fd9e5320c231ccc00            
bf7fff3f03529329e60180787            
73bcfffc48c0d4a9e4b4d2d4a            
000301e1fee1f8700000331ce            
a17ffc0efd000844cb7b1e3cf            
f3cfc8c6855eacdbf5867fa49            
1e0301e17a1e2318c703e1e01            
e1f8773bff73b034c8789e4fc            
a174b926cd1e17a33102edf03            
9e6319e7ffffdfe7f8fc0c000            
1e04821279d2dcebf5ce0c0b4            
61a859277bedfff8c7cfcce85            
e1d02409ce120846d9ce5eb7b            
12186e1ecdccdcea17b7e1efd            
bf7ffedc786da016db4b9e4cc            
40a01ccd86f3dce1e23140b03            
c0f87ffdfe7f9fe61a858c679            
805fe9e649619feccfff12249            
b3631330b440902d2f034cb7b            
c0f03ccf7bffcfc0c0000017a            
92787bf7cf4c884213b773848            
1e102e1fcff3fffe1cfc738cc            
4c97a330fccce792d3cf2d1ce            
739ce2117accfb7c0f8700078            
c0e8500387e1fcfbf47812000            
9e77b92586618b4120fc001fe            
9257a5e9b67f94adefb7d2cb4            
e1db661848333b740bffd2f03            
3f34b7fa313f14ab37ff9e478            
73bff3f285e1fcf1e03000000            
21084211fe7f8fcede31cce79            
73acd0c2cdc0fb7e1f7bffd4a            
edfffede85a16313f08480703            
e1ffffffcf001feccf0340a01            
9e57a6dacd4ca79ffc30529ce            
ccdce6d8b4edd32dedb66d848            
52a49bf54a331fe210847394a            
f3dfe73848000000c0b43f078            
212cd6d8788c6cd9e7b780679            
0c201edd026d8304c8843f3b7            
73902409cef3f87e1c00deefd            
121fec0d4a52b7b409021e34b            
5288452b7b211b640a7952902            
7f8fcedd7ae1d3273b87f3ecd            
8c5cee1efd926cd73878edf33            
529021e34b40a85cccfc73b4b            
6da85211b6d2d7afffffffd32            
40b8721285ccf338c43080733            
1e0303f0483f2fdc0f87c0f03            
40afd4c9fe121ce805fe92649            
210301e3ff9e4789e6fd739ce            
7380000186e1efdffe4961902            
c0f7b3f078000001e2313f2fd            
f3c00c0dfe73a316db335e800            
211fe00078a1685d2dfe33303            
123cf5287833249ffe0152a01            
9e5b66d848d2fff9e7b73f303            
d2cfc73afd7f884a14480c2fd            
52b876d848f3c84dec48333ff            
61b87ffecdb37cf2d34b52b33            
1214a7fbcf40902b358600285            
001ceb35023f0008c5b6ccecd            
61b4b61b4bc0f87a16499e5b6            
e1f87b37ffffc8400030121ce            
805cebf7ffc0e31333cfb3631            
b344852878a15b6211b6dec78            
8c7336d9b6f3d4a9e6fd8c7cf            
3f0b45e8781e387d2c84a177b            
52a85b3679fff032d2798c4b4            
330008c77b804b421048edc84            
738841e0300c00040a319e7ff            
e1f87739fe0c048c0fb79e601            
5eb87edd02c0e497fb033f000            
f3e7940b03a177bbf430332fd            
80685bf448edfff529b6d2d86            
61a79ffe014cb7bede01a15ce            
c0c00000fc1e37b8c601c0f03            
52acd6d800ccfb752acd331b6            
b34fcded326da79b3601739fe            
926016da31bf478edc30e1d4a            
1e3338c6498c43000249b3448            
001867f9b63330321030b3586            
f3e01bf57a926cd6197ac0ccc            
330008c4fc3f2fd5e8b421078            
21387e1d02f3c8473b0321201            
529025ea015e94a2d2cd52b4b            
3f3ffccf877f8488c6fdfff87            
2d0fc73bcfccfcf33132408cc            
52a79defffdecb4c0ecd8c5fe            
9e7cfc0efd40a013f3338c5fe            
7fbffffe3161a85f3fb79e430            
000308060180787e1f873f0fc            
000001e0780c000ccf87e1dce            
807333f0fc00303c0f7b0c279            
6d830a17ff8c6019e7cf2d186            
804783f3875eb4b212491e1ce            
40b03c0f03c0c00123fff3d32            
6d9ce927ff7f902b340033030            
bf6795eb03d2d324c8480c2fd            
210cc9e448123ff2d0ccf3cb4            
8c77b3f1cee1e01c0c0000000            
3f3cff3fcf8044880703ffdce            
0c186c0db6e1e016d9cebf5fe            
0c201c0f03b3787ffdfe7f848            
d2e317f9b6e1d86ffcb4e1cfc            
61a31a1484f3d7ae1e492134b            
c0d86ffc7812078804fc12030            
a15024c8483f17a73a79fff33            
73bcf926cd52bffe1d7a4c8fc            
edfff4c8000c0789e430c0f87            
6db87212cdcccfc4cbffded4a            
c0dce1e1fe7fa85000000c17a            
c0e019e685bf4fc330783f078            
40b0380601dedfe3f048331ce            
3f1fe2138733000000300c078            
3f14a9e733bf7878c4008c679            
6d97a331b6b3478ccd02ffecd            
2138773bff0c279330cc0c078            
edf870c3cf73a31619b6def7b            
f3d7a122858050233186dec30            
0c03000333ccfcfc0f0373902            
c0e018c4003f0b4bf7333f201            
a17ff3f333926794cb87bf7b7            
f3fff1e1fe3f1b60c0300c0cc            
e1d864c83040afd61b7b618cc            
2d201924300c2fd7fbb75eafd            
8c4b4a177b1e030c0fcf002cd            
00000807879e6010c000fffff            
1e0300000080787e1dfe4ca01            
0c0001e0fc1e3cf8c7ff8c703            
6194a5e9025ea79332cd5297a            
fff87e1f873f00000030330cc            
cce01e1dfed2dce1214a1e132            
6da7900084ffd7aa14006db87            
924fcded4a7f8fc0c1ce33048            
33249619ce6d8b4edf33409fe            
edd4a122fdbf6490c3333f2cd            
3f3ff7f9cee1f336d9b6a1502            
a15b6bf6cd925ceccd325e8fc            
a14ccfff4b9250273b7bccdb6            
1e0006198673b0380787a17cf            
dee8573a85edc00001ce5e830            
3f0fc210000c048f3fcfc0c00            
c0dce40a0100084f3fcff3c00            
ffdfe330fc9e4788c601e1c84            
8043052afd5e8784097a9e74b            
61b33f3e0152902122fdbf4cc            
1208473bcfe1fcfe1d0261884            
6dbb7924b42d0fcccd322d2fd            
4cbb7ccc30fff878c4b44c8cc            
40b87f3fb7c0e499257a0c3b7            
8c4300c0782d3ffe1f87e1d86            
804cc739fe3f0fc61b87e1f87            
c0f03805ceeddfeccf33c0c84            
002011e3ff3f0786dbcfd2d7a            
ccfcfeddfe7fb038c478331ce            
0c0fcffdfebf4002d0b4e1d7a            
3f186001326d8ccbf50292787            
40bcf73a853f07861a792134b            
9254accd325ebff8c4fccccb4            
40b03e1e85a1532c0e0100231            
0000021387c0f8780586e1f03            
6dafd738ccf3d86bf48461a49            
409024c9fe5ebffe1dfe8c484            
21084edd326dacd5e9fe80430            
d2fff40b8740b03120300c078            
8c4fcedc849e5ce001b6f3c00            
2d303fffb7bf5ce4c9861e279            
ffc301e0781e387210b4e1f87            
3333340b4bbf74bb35869277b            
b34486da853317a3f14ac0fb7            
408b43f2cda14fc73b4bccf33            
defffdec782d0b412132f3ecd            
8c6fdf3ccc4c932e1c30ccf7b            
1e0b40c0b41214a0c078f3cfc            
0034b120fc000fcccf33001fe            
3f1fe5e9cee1e0180400defff            
a1631925fe122fdc0dfe5e932            
4094ac0e79927ffedc8433231            
2d1b652afd12132b3631ffd4a            
c0f03e1f87618000c0fc7f9ce            
4cafd211ce120fcccd3273848            
d2d86c0f03bf54a332fde1e31            
2d0cc2d201b34307f8482d3cf            
e1c48805b673acdccc846d9fe            
f3c001e000739ce7f878e1f03            
3f0784cb03e1f7bf3e01c0e01            
9e4301e249d2f871e37b52a85            
e1ecd5e830a1679e1fb7000fc            
7fb03d2fff12231d2e31ccc48            
1e078fff03211cefff7bcce31            
cce85b36492d0fc40b7b3f2cd            
212012d279f3f4b6d800ccc00            
00186528780c0781e17a9e733            
2d132fff874c9fe9274b8c649            
1e0b49e4480c03040afd61b33            
decfc52b4bcce49ded8612084            
ffc480c0b400102d2e3192649            
213cf927b7ccd86ccccc8c74b            
f3ecd003331e0785eacdd2c00            
0c078c0e01ffc781e0003f000            
ccf87b3430807036dafd4c8cc            
b34486d830dee4912030807cf            
330481e0300c0fc3f3ff8c733            
80502924843f387bf601e1d02            
3f0782d387bf7ff8c70361800            
4c884b36fd3f3334cb87f3ecd            
73bff61a495e800b36858c430            
806cd529fec0db66d8fcc0d7a            
a1733d2c30b377bffefd5e986            
ccfcfe1e79d2d32528b440acd            
2d048bf43061800123cf0c14a            
0c030c0f87f3fff528fc0c078            
8c5fe6dbff925b6c0db652a31            
0c333a17cf3f2fd619b63f231            
3f0fc7fb87c0c301e048120fc            
5e8cc7f9fe7f8fc1e078c0f87            
e1f03c0c300c0785e8fc00000            
40b335eb03409029e4783f0cc            
a14ccccdb6528b4dee49ffe31            
8c6794ca85dee49ede798c484            
6d8cca14782134bd2db6edd86            
1e303d2f87e1f0300102a1787            
0c387b37cff3ccc330cc00000            
ded4a739029e4b46d93273a31            
9e5ce529b6331cec0f7b618b4            
8c679dedfe739029e4fc7fbff            
3f0fc1e14adef8761b4b21279            
3f0fc5eb03c0f0340800c0f03            
804cc213ff4ca790c34bedd32            
3f048e1ccc5e8009254a9e733            
330fc7f932806fdc0c30409fe            
52830927cfded326d98661800            
0000021333cccb49e7ffffc78            
c0e01c0e311e04873b87e1f03            
332310c387c0e8540bcfedc00            
1e279ccd7a8c679123036db87            
925ce1e231925fef3f334c848            
d2d021e03021387331cee1fcf            
e1d321217a7fafd6d8b48c649            
ccfb780601000304c8fce1f87            
c0f03c0cb4b34fc7383000000            
7fbcff3fb7ffd8680679ffd86            
cce85408b4d2ecdccdfe210cc            
defb7a14cc6197a3f30340b87            
c0f03c0f8773b87ccc30331ce            
000300c279dee01c0d86738cc            
c0f875ea792d2312d0ccf3c84            
fffff40a01b354a211b6807cf            
73878c0d02331fe7f8488c703            
1e0300c0781e279e1f87f3c84            
f3c780c2fd33030def0361a49            
1e07833084e1f87c0f8780601            
9e5ce1e084a1601dee79cce31            
000309e703def037fb03120b4            
6db876dbcf6da856d830c0e49            
210847fafdffc000008433030            
52acdbf4cc1217a21285a1649            
e1e015ea852134bedd4a21030            
b36fd210cc8c532f3f4b5e902            
8057accc48122851e24980733            
1e0783f0480c0303f1fef3d86            
1e0fc7fbcfe1ecd8c4cc40b87            
1e0fc7f8ccc0f33fffff33000            
618786d878a17872d04833000            
7f8fc3f078330000030361a79            
eddfeccd4a52b33211cec0e85            
f3c30f3dce739321e387330b4            
bf7878c448739323330373902            
21387f3f4b40830ccdce7fbff            
dec48000cc8c5b692448f3e85            
fff03b360140a31a14ccb354a            
000304cacd1e333804cccccfc            
cce011217a33303bf64961902            
2d17ac0d866d986a14fcdef33            
618cc1e231ffe01003b7332cd            
6da494cbb74c9326da4973878            
d2f03ede793333340848212cd            
2d249e1f33a14b43f38752afd            
618fc9e532edc483f0cc73986            
c0f03fff331e07812102a1787            
2d000f3c84738cc4c8789e679            
120303f0302d0cc1e3875e97a            
b37cfcce496da317397a4c932            
33303b373352a01def874c902            
e1f87b35fe00000f3c780c000            
73b87f3e0121201fff7bcce01            
4c90240b33a14cc3317a6d97a            
4cb036da49dee799e6019e4fc            
2d1868c679e1f876db03ede85            
e1d4a2d0b4c0e85927ffe1ccc            
5ebff5e80061848ffd020c0cc            
33285804780c3331234bedd4a            
4c878bf679ccf4b21285b3430            
c0fcf33231123334c8481e14a            
40932ccd02a16855e800ffd4a            
ffdfea1448330300c0fc6194a            
000306db872117a7fa7973878            
408842d30361b7bd2e49d2cb4            
9e4fc6d94a6d8300c387003cf            
edc30b3532924842d030ffccc            
9257ae1e014094a5e9ce2d048            
a1400120841237bffccc92601            
9e400806855e986b347873bff            
73a799e4b4333ff5e8787f932            
619023f0fc7f830a15fe52a49            
9e57abf4782d1feccc843f17a            
21048210fcbf679331029e733            
0c2cd7f9b69254a7fa3112303            
9e4cc0c20140bcf6194ac0dfe            
120fc9e5b6ede855ea799e586            
00078b34846da493f08492448            
4c8b44c8fcffccc2d285a1601            
e1c8473b4b9e631001ceedc00            
e1f87330483f07800030210b4            
21201f3dfef3d020c1323317a            
80484925b61e0fc33084330fc            
c0c4892787f3cb4c0dfe33231            
0c0fc3304812201ccfff7f9fe            
2d0fc8064961b4bccc48bf787            
210cc61878e1d4a924ccffe85            
9e733ccd8673b87331cebf430            
f3f4bc0e011e00000333618fc            
c0f03ccc481e0ccc0f87e1f87            
c0e85123ff408fc6d9fe2d17a            
4cacd8054a528b41e279529ce            
9258633048cccb43f0fcd2c00            
0c03040800e1c48b37ffc0e01            
5eb4b213033f2312d0cca1787            
def87b348421387d2c786da49            
5e9ce0c0302d285e1f87738cc            
73b03c0f33a14fc0c2012d285            
0c3037f84861a01a1484d2db6            
1e13252a854c9fe8c4308c7b7            
61bcf1e14a1e2798c6cd0c186            
b36492114ac0f87c0e7961848            
b34b42d1b67f9862d279ccd86            
cccfc40932a1484bf649c0fcf            
002318c4781e0785e84861acd            
1214a12387a153252932b35b6            
ccd02807cf8c77b6d9ce1e084            
8c685c0f035e87861b03b34fc            
3f333212496da49c0c7852986            
0c102f3e49924485ea0161a31            
529b6123cfa16cd0c18600132            
120b4924cca14849e601cce31            
