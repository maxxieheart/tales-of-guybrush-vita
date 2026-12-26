-- For the automatic player, chapters 4 and 5: what they share. Given after player.lua and before the chapter's own file
-- (--play tests/port/player.lua --play tests/port/player_late.lua --play tests/port/player_4.lua).
BotLogic = {}
BotKeep = {}
function BotL(k) local v = nil pcall(function() v = LogicGet(k) end) return v end
function BotPos(a) local ok, p = pcall(AgentGetWorldPos, a) return ok and p or nil end
function BotHas(n) for _,i in ipairs(BotItems()) do if string.lower(i.name) == string.lower(n) then return true end end return false end
function BotStory()   -- the story's switches by name
  local t = {}
  for k,v in string.gmatch(TestLogic(), '([^=\n]+)=([^\n]*)') do t[k] = v end
  return t
end
function BotIs(k) return BotStory()[k] == 'true' end
function BotWatch()   -- what changed in the story since the last look
  local first = not TestKeep('story')
  TestKeep('story','1')
  for k,v in pairs(BotStory()) do
    local was = TestKeep('story '..k)
    if v ~= was then
      if not first then
        BotLog('STORY %s = %s', k, v)
        if not BotKeep[k] and not string.find(k,'^nTimer') then BotNext() end
        if k == 'bFinishedGame' and v == 'true' then BotLog('THE CHAPTER IS WON') end
      end
      TestKeep('story '..k, v)
    end
  end
  local h = ''
  for _,i in ipairs(BotItems()) do h = h..' '..i.name end
  if h ~= BotHeld then BotLog('HOLDS%s', h) BotHeld = h TestKeep('held', h) BotNext() end
end
function BotPlace() return (string.gsub(string.gsub(string.lower(BotScene()),'^adv_',''),'%.scene$','')) end
BotLinks = {}   -- place -> what leads out of it, and where to
BotLines = {}   -- lines right whenever they are offered
function BotWish() return {} end
function BotRoute(from, to)   -- the first step from here to there
  if from == to then return nil end
  local q, seen, i = {{from,nil}}, {[from]=true}, 1
  while q[i] do
    for _,l in ipairs(BotLinks[q[i][1]] or {}) do
      if not seen[l[2]] then
        seen[l[2]] = true
        local f = q[i][2] or l[1]
        if l[2] == to then return f, l[1] end
        q[#q+1] = {l[2], f}
      end
    end
    i = i + 1
  end
  return nil
end
function BotLine(t)   -- which of the lines the story wants said; nil: any
  local lists = {}
  local say = BotWant and BotWant.say
  if type(say) == 'function' then say = say(t) end
  if say then lists[1] = say end
  lists[#lists+1] = type(BotLines) == 'function' and BotLines(t) or BotLines
  for _,l in ipairs(lists) do for _,p in ipairs(l) do
    local best, bi = nil, nil
    for i,x in ipairs(t) do if string.find(x,p) then local c = tonumber(TestKeep('said '..x) or 0) if best == nil or c < best then best, bi = c, i end end end
    if bi and best < 15 then return bi end
  end end
end
local acts1 = BotActions1 or BotActions
BotActions1 = acts1
function BotActions()   -- and the places where a talk begins by itself
  local t = acts1()
  if BotListed ~= BotScene() then BotListed = BotScene() for _,x in ipairs(t) do if x.go then BotLog('  WAY %s [%s]', x.key, string.gsub(x.cmd or '','%s+',' ')) end end end
  for _,a in ipairs(SceneGetAgents(Game_GetScene()) or {}) do
    local nm = AgentGetName(a)
    if string.find(nm,'^trigger_dialog') then
      local on = false pcall(function() on = AgentGetProperty(a,'Trigger Enabled') end)
      if on then t[#t+1] = {key=BotScene()..' walk '..nm, agent=a, go=true, rank=2, cmd='talk'} end
    end
  end
  return t
end
local function useName(n) local u = nil pcall(function() u = AgentGetProperty(AgentFind(n),'Useable - Name') end) return u end
local function reach(a)   -- a point of the screen where a click hits it, or something that stands for it
  local n, u = AgentGetName(a), nil
  pcall(function() u = AgentGetProperty(a,'Useable - Name') end)
  for y=0.03,0.98,0.03 do for x=0.03,0.98,0.025 do
    local h = TestPick(x,y)
    if h == n or (h and h ~= '' and u and useName(h) == u) then return x, y end
  end end
end
function BotClickAt(x, y, code)
  TestInput(784, 0, x, y)
  TestInput(code or 768, 0, x, y) for i=1,3 do Yield() end TestInput(code or 768, 1, x, y)
end
function BotClick(a)   -- only what a player could click: nothing covered by something else, nothing outside the picture
  local n = AgentGetName(a)
  for try=1,3 do
    if BotRealClick(a) then BotReal = BotReal + 1 return true end
    local x, y = reach(a)
    if x then BotClickAt(x,y) BotReal = BotReal + 1 return true end
    if try == 3 or Game_GetMode() ~= eModeNavigate then break end
    local p, q = BotPos(a), BotPos(Game_GetPlayer())
    if try == 1 then pcall(function() p = PathAgentGetUsePosition(Game_GetPlayer(), a) end) end   -- (where the game has him stand for it: straight at them, chapter 5's parrots fly off)
    if try == 2 then p.x, p.z = p.x + (q.x-p.x)*0.3, p.z + (q.z-p.z)*0.3 end
    PathAgentTo(Game_GetPlayer(), p)
    for i=1,900 do Yield() if not PathAgentIsPathing(Game_GetPlayer()) or Game_GetMode() ~= eModeNavigate then break end end
    if Game_GetMode() ~= eModeNavigate then return end
    for i=1,30 do Yield() end
  end
  BotFake = BotFake + 1
  local p = AgentGetScreenPos(a)
  BotLog('  (%s cannot be clicked: at %.2f %.2f there is %s)', n, p.x, p.y, tostring(TestPick(p.x,p.y)))
end
function BotNear() return {} end   -- what to do in the close-up that is up, in order
function BotCloseUp()
  for i=1,45 do Yield() if Game_GetMode() ~= eModeCloseUp then return end end
  if DialogIsRunning() then return end
  local acts, near = BotActions(), BotNear()
  if #near > 0 then   -- (a thing may take a few seconds to be there: the dirt in chapter 5's grave)
    for i=1,300 do
      if i % 30 == 0 then acts = BotActions() end
      local up = false
      for _,k in ipairs(near) do for _,a in ipairs(acts) do if string.find(string.lower(a.key), ' '..string.lower(k)..'$') then up = true end end end
      if up or Game_GetMode() ~= eModeCloseUp or DialogIsRunning() then break end
      Yield()
    end
    if Game_GetMode() ~= eModeCloseUp or DialogIsRunning() then return end
  end
  for _,k in ipairs(near) do
    for _,a in ipairs(acts) do
      local r = BotTries('near '..k)
      if string.find(string.lower(a.key), ' '..string.lower(k)..'$') and not (r and r.epoch == BotEpoch and r.n >= 6) then
        BotNote('near '..k)
        BotLog('  CLOSE-UP %s', k)
        if a.item then Inventory_ActivateItem(a.item.id) for i=1,3 do Yield() end else pcall(Inventory_ClearActiveItem) end
        if BotClick(a.agent) then for i=1,20 do Yield() end BotWatch() return end
      end
    end
    BotLog('  (the close-up does not offer %s)', k)
  end
  BotLog('  out of the close-up')
  pcall(Inventory_ClearActiveItem)
  BotClickAt(0.5, 0.5, 769)
  for i=1,60 do Yield() if Game_GetMode() ~= eModeCloseUp then return end end
  if not DialogIsRunning() and Game_GetMode() == eModeCloseUp then BotLog('  (the right button does not leave it)') CloseUp_Exit() end
end
local out1 = BotModeOut1 or BotModeOut
BotModeOut1 = out1
function BotModeOut()
  if Game_GetMode() == eModeCloseUp then return BotCloseUp() end
  if Game_GetMode() == eModeMiniGame and BotMini then return BotMini() end
  return out1()
end
