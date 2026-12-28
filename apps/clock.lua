local function clock(t)
  local m,s=t//60%60,t%60
  return (t<3600 and "" or t//3600 ..(m<10 and ":0" or ":"))..m..(s<10 and ":0" or ":")..s
end
