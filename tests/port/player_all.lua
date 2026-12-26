-- Everything a player could do in a place, one thing after the other, each from the same saved game: given after player.lua
-- (and a chapter's own file, player_2.lua). Not the way through the story but the by-ways: every object used, every item on
-- everything that has an answer to it and one on each thing that has none, every item looked at, every way out, every line
-- of every talk.
--
--   script_run <data root> <archives...> --pc MonkeyIsland102.exe --fps 30 --saves <folder with bot_100.save>
--              -x "60:TestKeep('all','bot_100.save') LoadGame('bot_100.save')" --play tests/port/player.lua
--              --play tests/port/player_2.lua --play tests/port/player_all.lua -f 400000
--
-- In the log: "ALL <n> of <m>: <action>" what it does; "-> ..." what came of it: "back" the player can act again in the same
-- place, "story" the story moved on, "place" somewhere else now (both: the saved game is loaded again before the next),
-- "STUCK" nothing for 60,000 frames - look there. The end is "ALL DONE".
local function keep(k, v) if v == nil then return TestKeep('all '..k) end TestKeep('all '..k, v) end   -- (over a change of place)
local save = TestKeep('all')
local function reload() keep('state','load') BotLog('ALL (the saved game again)') LoadGame(save) for i=1,200 do Yield() end end
local function came(what, n) BotLog('ALL   -> %s, %d frames, in %s', what, n or 0, BotPlace()) end
function BotLine(t)   -- the line said least comes; how many here were never said?
  local left = 0
  for _,x in ipairs(t) do if not TestKeep('said '..x) then left = left + 1 end end
  if left > 1 then keep('unsaid','1') end
  return nil
end
local actions = BotActions
function BotActions()
  local t = actions()
  local items, dlg = BotItems(), Game_GetSceneDialog()
  local n, seen = 0, {}
  for _,a in ipairs(t) do if a.agent and not a.item and not a.go then seen[#seen+1] = a end end
  for _,a in ipairs(seen) do   -- an item on something that has no answer of its own to it
    local _,_,u = string.find(a.key,' use_(.*)$')
    for k=1,#items do
      local i = items[math.mod(n+k,#items)+1]
      if u and not DialogExists(dlg,'use_'..i.name..'_'..u,true) then t[#t+1] = {key=a.key..' with an item', agent=a.agent, item=i, rank=0} break end
    end
    n = n + 1
  end
  return t
end
function BotMain()
  for i=1,100 do Yield() end
  local state = keep('state')
  local t0 = tonumber(keep('since') or 0)
  if state == 'doing' then   -- (a change of place ends every script's thread: started again in the new one)
    local ok = BotIdle(60000)
    came(ok and 'place' or 'STUCK after a change of place', BotFrame - t0)
    reload() return
  end
  BotIdle(60000)
  BotWatch()
  local place = BotPlace()
  while true do
    -- what there is to do here now; what a talk or a look has brought is new each time
    local acts, n, todo = {}, 0, nil
    for _,a in ipairs(BotActions()) do acts[#acts+1] = a end
    table.sort(acts, function(a,b) return a.key < b.key end)
    for _,a in ipairs(acts) do if keep('did '..a.key) == '1' then n = n + 1 elseif not todo then todo = a end end
    if not todo then BotLog('ALL DONE: %d actions in %s of %s', n, place, tostring(save)) keep('state','done') TestEnd() while true do Yield() end end
    local times = tonumber(keep('times '..todo.key) or 0) + 1
    keep('times '..todo.key, tostring(times)) keep('did '..todo.key, '1') keep('state','doing') keep('since', tostring(BotFrame)) keep('key', todo.key) keep('unsaid','0')
    local epoch, t = BotEpoch, BotFrame
    BotLog('ALL %d of %d: %s%s', n+1, #acts, todo.key, times > 1 and ' (again, for the other lines)' or '')
    if todo.look then   -- (chapter 2 opens the close look only from the inventory)
      BotNote(todo.key)
      TestInput(73,0,0.5,0.5) Yield() Yield() TestInput(73,1,0.5,0.5)
      for i=1,120 do Yield() if Game_GetMode() == eModeInventory then break end end
      for i=1,30 do Yield() end
      Inventory_ExamineItem(todo.item.id)
      for i=1,90 do Yield() if Game_GetMode() == eModeExamine then break end end
      if Game_GetMode() ~= eModeExamine then BotLog('ALL   (no close look came up)') end
    else BotDo(todo) end
    local ok = BotIdle(60000)
    if keep('unsaid') == '1' and times < 15 then keep('did '..todo.key, '0') end
    BotWatch()
    if not ok then came('STUCK', BotFrame - t) BotModeOut() reload() return end
    local moved = BotPlace() ~= place
    came(moved and 'place' or (BotEpoch ~= epoch and 'story' or 'back'), BotFrame - t)
    keep('state','here')
    if moved or BotEpoch ~= epoch then reload() return end
  end
end
