-- An automatic player for chapter 1: it plays from a new game to the credits by itself, inside the game's own
-- scripts. It clicks where the things are on the screen (the port's own picking decides what a click hits), picks
-- dialog lines, uses and combines what it holds, and goes to the next place through the exits and the map. What the
-- story needs next stands in BotWish; where that has nothing (the ship at the start) it tries whatever it has tried
-- least since the story last moved on.
--
--   script_run <data root> <archives...> --pc MonkeyIsland101.exe --fps 30 --saves <new empty folder>
--              -x "60:Game_New()" --play tests/port/player.lua -f 250000 > player.log
--
-- From a save instead: -x "60:LoadGame('bot_050.save')". It saves at every step of the story (bot_<step>.save), so
-- a problem can be looked at from just before it. About 2 minutes on a PC for the 110 minutes of the game.
--
-- In the log: "BOT <frame> STORY ..." the story moved on; WANTS what the story needs and where; DO what it does;
-- CHOICE the dialog line it picks; HOLDS the inventory; STUCK nothing it can do for 20,000 frames - look there.
-- The end is "THE CHAPTER IS WON", and the last lines should say 0 script errors.
-- It draws nothing: that a picture is right it cannot tell.
BotT0 = GetFrameNumber and GetFrameNumber() or 0
BotFrame = tonumber(TestKeep('frame') or 0)
local function s(v) return tostring(v) end
function BotLog(f, ...) print('BOT '..BotFrame..' '..string.format(f, ...)) end
BotLogic = {'nAct','bCrossedShips','bGotRootBeer','bGotRootBeerFizzy','bGotCutlassEnchanted','bGotMonkeyCoffin','bGotVoodooRecipe','bGrogHasMints','bGrogHasRoots','bBrokeRootBeerBottle','bEnteredBeach','bStartedFight','bFoundTreasure','bSeizedShip','bGotMapDeepGut','bGotClub41Card','bGotGrogatiniSword','bGotActionFigure','bGotActionFigureBlack','bGotActionFigureNinja','bHasActionFigureSword','bBuriedTreasure','bGotMapDoro','bGaveDoroMap','bGotMiniBomb','bGotMiniBombLit','bStartedGreaseFire','bBombInUndies','bUnicornsShattered','bShattered','bTalkedToWinslow','bEnteredShip','bOnShip','bEnteredLab','bEscapedLab','bFreedJacques','bFedMonkey','bGotXRay','bGotBottleHemlock','bGotBottleBreaker','bBrokeMerfolkNose','bGotMapHemlock','bGotEyeOfTheManatee','bGotMapHemlockEye','bEnteredVoodooLady','bGotPyriteParrot','bGotLocketVoodooLady','bGotMerFolkVane','bGotCheeseWheel','bGotCheeseWheelImprinted','bGotUTube','bFoundMerFolkDoor','bFoundMerfolkDoor','bMerfolkDoorOpened','bOpenedIdols','bIdolsOpened','bIdol1Unlocked','bIdol2Unlocked','bIdol3Unlocked','bIdol4Unlocked','bIdol1Solved','bIdol2Solved','bIdol3Solved','bUsedDeSingeOnIdol','bUsedFlowerPotOnIdol','bGotDesingeToFollowGuybrush','bDeSingeInJungle','bDesingeDistracted','bReversedWinds','bUsingIdol','bStuckInTar','bBrokeBarrel','bBarrelRolled','bOnFinaleBridge','bWonGame','bStartedHunt','bFinishedHuntTutorial','iCurrentPseudoroom','sCurrentTreasureMapCombo','sLastTreasureMapCombo','iCurrentMapCodeKeyIndex','bCommentedOnFirstMapStep','sUnlockedMapRooms','nLabSlide','nLabStation','bLabTableUp'}
BotKeep = {iCurrentPseudoroom=true, sCurrentTreasureMapCombo=true, sLastTreasureMapCombo=true, iCurrentMapCodeKeyIndex=true, bCommentedOnFirstMapStep=true, bOnShip=true, bUsingIdol=true, nLabSlide=true, nLabStation=true, bLabTableUp=true}   -- (come and go: no progress)
BotEpoch = tonumber(TestKeep('epoch') or 0)
BotHeld = TestKeep('held') or ''
function BotNext() BotEpoch = BotEpoch + 1 TestKeep('epoch', s(BotEpoch)) end
function BotItems()
  local t = {}
  for k,v in pairs(_G) do
    if type(k)=='string' and string.sub(k,1,5)=='kItem' and type(v)=='string' and Inventory_ItemExists(v) then
      local n = nil
      pcall(function() n = AgentGetProperty(AgentFind(v),'Item - Useable Name') end)
      if not n or n=='' then pcall(function() n = AgentGetProperty(AgentFind(v),'Item - Name') end) end
      t[#t+1] = {id=v, k=k, name=n or string.gsub(v,'^ui_item_','')}
    end
  end
  table.sort(t, function(a,b) return a.id<b.id end)
  return t
end
function BotWatch()   -- what changed in the story since the last look
  for _,k in ipairs(BotLogic) do
    local v = nil pcall(function() v = LogicGet(k) end)
    local was = TestKeep('story '..k)
    if s(v) ~= (was or 'nil') then
      if was ~= nil or (v ~= nil and v ~= false) then BotLog('STORY %s = %s', k, s(v)) if not BotKeep[k] then BotNext() end end
      if k == 'bWonGame' and v == true then BotLog('THE CHAPTER IS WON') end
      TestKeep('story '..k, s(v))
    end
  end
  local h = ''
  for _,i in ipairs(BotItems()) do h = h..' '..i.name end
  if h ~= BotHeld then BotLog('HOLDS%s', h) BotHeld = h TestKeep('held', h) BotNext() end
end
function BotScene() local n='?' pcall(function() n = AgentGetName(SceneGetSceneAgent(Game_GetScene())) end) return n end
local function busy()
  local m = Game_GetMode()
  if m == eModeDialog then return true end
  if DialogIsRunning() and m ~= eModeNavigate then return true end
  if PathAgentIsPathing(Game_GetPlayer()) then return true end
  return false
end
function BotRealClick(a, code)   -- a click where the agent is on the screen, if that would hit it
  local p = AgentGetSelectionScreenPos(a) or AgentGetScreenPos(a)
  local nm = AgentGetName(a)
  local function hit(x,y) return x>0.01 and x<0.99 and y>0.01 and y<0.99 and TestPick(x,y)==nm end
  local x, y = p.x, p.y
  if not hit(x,y) then
    local found = false
    for _,d in ipairs{{0.02,0},{-0.02,0},{0,0.02},{0,-0.02},{0.05,0},{-0.05,0},{0,0.05},{0,-0.05},{0.03,0.06},{-0.03,0.06},{0.1,0},{-0.1,0}} do
      if hit(x+d[1],y+d[2]) then x, y, found = x+d[1], y+d[2], true break end
    end
    if not found then return false end
  end
  TestInput(784, 0, x, y)   -- (the pointer gets there first, as a mouse or a finger does)
  TestInput(code or 768, 0, x, y) for i=1,3 do Yield() end TestInput(code or 768, 1, x, y)
  return true
end
BotPicked = {}
BotChoiceUp = false
do local o = Dialog_OnChoice Dialog_OnChoice = function(...) BotChoiceUp = true return o(...) end end   -- (the engine asks for a line)
function BotChoices()   -- a dialog's choices are up: the line picked least
  if not BotChoiceUp then return false end
  local id = DialogGetCurrentID()
  local n = id and DialogGetNumChoices(id) or 0
  if n < 1 then return false end
  for i=1,600 do Yield() if Dialog_IsInputEnabled() then break end end   -- (the list opens)
  for i=1,300 do local a = AgentFind('ui_dialog_choice1') Yield() if a and not AgentIsHidden(a) then break end end
  for i=1,30 do Yield() end   -- (a click while it slides in is not taken)
  local best, bi, bt, all = nil, nil, nil, {}
  for i=1,n do
    local t = s(DialogGetChoiceDispText(id,i)) if t == '' then t = '(first line) '..s(DialogGetChoiceFirstLine(id,i)) local a = AgentFind('ui_dialog_choice'..i) local x = nil pcall(function() x = a and AgentGetProperty(a,'Text String') end) t = t..' [shown: '..s(x)..']' end
    local c = tonumber(TestKeep('said '..t) or 0) + i*0.01
    if best == nil or c < best then best, bi, bt = c, i, t end
    all[i] = t
  end
  local want = BotLine and BotLine(all)   -- (a chapter's own file may know what to say)
  if want then bi, bt = want, all[want] end
  TestKeep('said '..bt, s(tonumber(TestKeep('said '..bt) or 0) + 1))
  BotLog('CHOICE %d of %d: %s', bi, n, bt)
  BotChoiceUp = false
  local row = bi   -- (four lines are shown; the others come with the arrow below them)
  if bi > 4 then
    for k=5,bi do
      local d = AgentFind('ui_dialog_arrowScrollDown')
      if d and not AgentIsHidden(d) and BotRealClick(d) then row = 4 for i=1,15 do Yield() end end
    end
  end
  local a = AgentFind('ui_dialog_choice'..row)
  local ok = a and BotRealClick(a)
  if not ok then BotLog('  (no real click on it: picked directly)') DialogSelectChoice(id,bi) end
  for i=1,60 do Yield() if BotChoiceUp then return true end end
  if ok and Dialog_IsInputEnabled() and not AgentIsHidden(a) then BotLog('  (not taken: once more)') BotRealClick(a) for i=1,60 do Yield() if BotChoiceUp then return true end end end
  return true
end
function BotModeOut()   -- leave whatever is in front of the game
  local m = Game_GetMode()
  if m == eModeInventory then Inventory_Close()
  elseif m == eModeExamine then ThreadStart(Examine_OnMouseR, {code=769,type=0,x=0,y=0,controller=0})
  elseif m == eModeDialogBox then
    local a = AgentFind('ui_dialogBox_buttonYes') if not a or AgentIsHidden(a) then a = AgentFind('ui_dialogBox_buttonOkay') end
    if a then ThreadStart(DialogBox_OnRollOn, {agent=a,agentName=AgentGetName(a),code=800,type=0,x=0,y=0}) Yield() Yield() ThreadStart(DialogBox_OnMouseL, {agent=a,agentName=AgentGetName(a),code=768,type=0,x=0,y=0}) end
  elseif m == eModeCloseUp then CloseUp_Exit()
  elseif m == eModeMenu then Menu_Close()
  end
end
function BotIdle(limit)   -- until the player could act again; false: it took longer than `limit` frames
  local calm, n = 0, 0
  while calm < 12 do
    Yield()
    n = n + 1
    if BotChoices() then calm = 0
    elseif Game_GetMode() == eModeExamine and not DialogIsRunning() then BotExamine() calm = 0
    elseif Game_GetMode() == eModeMap then BotMap() calm = 0
    elseif busy() then calm = 0
    elseif Game_GetMode() == eModeNavigate then calm = calm + 1
    elseif Game_GetMode() ~= eModeDialog then
      calm = 0
      if n % 60 == 59 then BotLog('leaving mode %s', s(Game_GetMode())) BotModeOut() end
    end
    if n > limit then return false end
  end
  return true
end

-- what the story needs next: {place, action} in order (the actions are the game's own dialog items)
local function L(k) local v = nil pcall(function() v = LogicGet(k) end) return v end
local function has(id) return id ~= nil and Inventory_ItemExists(id) end
function BotPlace()
  local n = BotScene()
  local _,_,r = string.find(n,'_pseudo(%d+)')
  if r then return 'J'..r end
  if string.find(n,'TownDock') then return 'Dock' end
  if string.find(n,'TownBeach') then return 'Beach' end
  if string.find(n,'oodooLady') then return 'Voodoo' end
  if string.find(n,'Marquis') then return 'Lab' end
  if string.find(n,'act3') then return 'Finale' end
  return n
end
function BotHunt()   -- the rooms a treasure map leads through, in order; the next one
  local cur = L'sCurrentTreasureMapCombo'
  if not L'bStartedHunt' or type(cur) ~= 'string' then return nil end
  for _,i in ipairs{2,1} do
    local c = kTreasureMapCombos and kTreasureMapCombos[i]
    if c and string.sub(c,1,string.len(cur)) == cur then
      local _,_,n = string.find(string.sub(c,string.len(cur)+1),'(%d+)')
      if n == '15' then return 'J10', 'use_deSingeFlowerPot_wishingWell' end
      if n == '16' then return 'J12', 'around' end
      if n then return 'J'..n, 'arrive' end
    end
  end
  return nil
end
BotTurn = 0
function BotLab(w)   -- De Singe's table: the monkey goes where the slide shows; shocked there it drops what it holds
  local dir, up, slide, st = L'nLabTableDir', L'bLabTableUp', L'nLabSlide', L'nLabStation'
  local function at(d, u, key)   -- turn the table to a side (1 away, 2 right, 3 toward, 4 left) and tilt, then act
    if dir ~= d then BotTurn = d w('Lab','turn') elseif (up and true or false) ~= u then w('Lab','tilt') else w('Lab',key) end
  end
  local function monkey(to)      -- the monkey to that station
    if slide ~= to then return at(4, true, 'use_slideBell') end
    return at(4, false, 'use_pedalBanana')
  end
  local shocked2, inserted, shocked3 = TestKeep('lab shocked 2'), TestKeep('lab inserted'), TestKeep('lab shocked 3')
  if not L'bFreedJacques' then
    if has(kItemKeyMonkey) then return at(1, true, 'use_monkeyKey_monkeyCage') end
    return at(2, true, 'use_monkeyKey')
  end
  if has(kItemXray) then TestKeep('lab inserted','1') return at(4, true, 'use_xray_slideStack') end
  if not inserted then
    if shocked2 then return at(3, false, 'use_xray') end
    if st == 2 then return at(4, false, 'use_pedalShock') end
    return monkey(2)
  end
  if not shocked3 then
    if st == 3 then return at(4, false, 'use_pedalShock') end
    return monkey(3)
  end
  return monkey(1)
end
function BotIdols(w)   -- the four idols: the wheels, the missing parts, the vane on top, then the key
  local wheels = {'A','B','C','D'}
  for i=1,4 do
    if not L('bIdol'..i..'Solved') then
      local at = 'J'..i
      if i == 4 and not L'bUsedDeSingeOnIdol' then
        if not has(kItemUTube) then w('Dock','use_crimpdigit') return end   -- (broken in the bottle breaker: he gives another)
        if L'bDesingeDistracted' then w(at,'use_uTube_deSingeRifle') else w(at,'use_deSinge') end
        w(at,'use_idol4') return
      end
      if not L'bUsingIdol' then w(at,'use_idol'..i) return end
      if i == 3 and has(kItemCheeseWheelImprinted) then w(at,'use_cheeseWheelImprinted_idol3spin1') w(at,'use_cheeseWheel_idol3spin1') w(at,'use_cheeseWheel_idol3') end
      if i == 2 and not L'bUsedFlowerPotOnIdol' and has(kItemFlowerPot) then w(at,'use_deSingeFlowerPot_idol2Spin2') end
      local want = kIdolWinningStates and kIdolWinningStates[i]
      for k=1,3 do
        local now = L('iIdol'..wheels[i]..'Wheel'..k..'State')
        if want and now ~= want[k] then w(at,'use_idol'..i..'Spin'..k) return end
      end
      if has(kItemVane) then w(at,'use_merFolkVane_idol'..i..'spin1') w(at,'use_merFolkVane_idol'..i..'Top') w(at,'use_merFolkVane_idol'..i) end
      w(at,'use_merFolkMachineKey_idol'..i..'KeySocket')
      return
    end
  end
end
function BotWish()
  local W = {}
  local function w(place, key) W[#W+1] = {place=place, key=key} end
  if not L'bEnteredBeach' then return W end
  local act = L'nAct' or 1
  if act == 1 then
    if not L'bStartedFight' then
      if not L'bGotClub41Card' then w('Dock','use_clotheslineSock') else w('Beach','use_club41Card_club41Door') end
      return W
    end
    if not L'bSeizedShip' then
      if L'bBombInUndies' then w('Dock','use_clothesline') return W end
      if not L'bSlidDownPlank' and not L'bStartedGreaseFire' then w('Dock','use_plank') end   -- (Winslow lets it down: then the chain is hot)
      if not L'bStartedGreaseFire' then w('Dock','use_anchorChain') end
      if has(kItemMiniBombLit) then w('Dock','use_miniBomb_clotheslineUnderwear') return W end
      if L'bUnicornsShattered' then w('Dock','use_clothesline')
      elseif has(kItemMiniBomb) then w('Dock','use_miniBomb_greaseFire')
      elseif L'bStartedFight' then w('J9','use_miniBombPile') end
    end
    if L'bStartedFight' and not L'bFoundTreasure' then
      local hunt, what = BotHunt()
      if L'bBuriedTreasure' then w('J7','use_mapDoro_doro')
      elseif not L'bGotMapDoro' then w('J7','use_doro')
      elseif not (has(kItemFigurine) or has(kItemFigurineBlack) or has(kItemFigurineSword) or has(kItemFigurineNinja)) then w('J7','use_actionFigurePile') w('J7','use_doro')
      elseif has(kItemFigurine) then
        if has(kItemGrogatiniSword) then w(nil,'combine_actionFigure_grogatiniSword') else w('Beach','use_grogatiniSword') end
      elseif has(kItemFigurineSword) then w('Beach','use_actionFigureSword_keelhaulerInkVat')
      elseif has(kItemFigurineNinja) then
        if string.find(s(L'sUnlockedMapRooms'),'ui_map_locationX') then w('J13','use_actionFigureNinja_xSpotDoro')
        elseif hunt then w(hunt,what)
        else w('J10','use_mapDoro_wishingWell') end
      end
    end
    if L'bStartedFight' and L'bFoundTreasure' and L'bSeizedShip' then
      if not L'bGotMapDeepGut' then w('Beach','use_keelhaulerDoor') w('Beach','use_nipperkin')
      elseif not L'bEnteredVoodooLady' then w('J8','use_doorVoodooLadyInterior')
      elseif BotPlace() == 'Voodoo' then
        if not L'bGotLocketVoodooLady' then w('Voodoo','use_voodooLady') end
        w('Voodoo','use_doorJungle')
      else w('Dock','use_deSingeDoor') end
    end
  elseif act == 2 then
    local here = BotPlace()
    local hunt, what = BotHunt()
    if here == 'Lab' then BotLab(w) return W end
    if not L'bEnteredVoodooLady' then w('J8','use_doorVoodooLadyInterior') return W end
    if here == 'Voodoo' then
      if not L'bGotLocketVoodooLady' then w('Voodoo','use_voodooLady') end
      if not L'bGotBottleHemlock' then w('Voodoo','use_bottleHemlock') end
      if not L'bGotPyriteParrot' then w('Voodoo','use_pyriteParrot') end
      w('Voodoo','use_doorJungle')
      return W
    end
    if not L'bEscapedLab' then w('Dock','use_deSingeDoor') w('Dock','use_deSinge') end
    if not L'bGotBottleHemlock' or not L'bGotPyriteParrot' then w('J8','use_doorVoodooLadyInterior') end
    if not L'bGotMerFolkVane' then w('J8','use_merFolkVane') end
    if not L'bGotMapHemlock' then
      if here == 'Dock' and TestSelectable('obj_bottleBreaker') then TestKeep('breaker shown','1') end
      if L'bGotBottleHemlock' and not L'bGotBottleBreaker' and not L'bUnicornsShattered' and not L'bOnShip' and not TestKeep('breaker shown') then
        w('Dock','use_crimpdigit') return W   -- (the glass blower shows it to someone with a bottle; before the unicorns are shot)
      end
      if L'bUnicornsShattered' and L'bOnShip' then w('Dock','use_exit') w('Dock','use_anchorChain')
      elseif L'bUnicornsShattered' then
        if not has(kItemBottle) then w('Dock','use_bottleHemlock') end
        if not has(kItemBottleBreaker) then w('Dock','use_bottleBreaker') end
        if has(kItemBottle) and has(kItemBottleBreaker) then w('Dock','combine_bottleBreaker_bottleHemlock') w(nil,'combine_bottleBreaker_bottleHemlock') end
      elseif L'bOnShip' then
        if not L'bGotCheeseWheel' then w('Dock','use_cheeseWheel') end
        if has(kItemBottle) then w('Dock','use_bottleHemlock_cannon') end
        w('Dock','use_cannon')
      else w('Dock','use_anchorChain') end
    end
    if L'bOnShip' then w('Dock','use_exit') w('Dock','use_anchorChain') end
    if L'bGotMapHemlock' and not L'bGotEyeOfTheManatee' then w('Beach','use_mcGee') end
    if has(kItemMapHemlock) and has(kItemEyeOfManatee) then w(nil,'combine_eyeOfTheManatee_mapHemlock') end
    if has(kItemCheeseWheel) and not L'bGotCheeseWheelImprinted' then w('Beach','use_cheeseWheel_courthouseJailCarvings') end
    if has(kItemMapHemlockEye) and not L'bFoundMerfolkDoor' then
      if hunt then w(hunt,what) else w('J11','use_mapHemlockEye_altar') end
    end
    if L'bFoundMerfolkDoor' and not L'bMerfolkDoorOpened' then
      if not L'bBrokeMerfolkNose' then w('J6','use_bottleBreaker_merFolkDoorAxle')
      elseif has(kItemParrot) then w('J6','use_pyriteParrot_merFolkDoorHole')
      elseif not has(kItemDoorFace) and not L'bGotDesingeToFollowGuybrush' then w('J6','use_faceDoorMerFolk')   -- (the proof for De Singe)
      else w('Dock','use_deSinge') w('Dock','use_deSingeDoor') w('Dock','use_DeSinge') end
    end
    if L'bMerfolkDoorOpened' and not has(kItemTool) then w('J6','use_merFolkDoor') end
    if has(kItemTool) and not L'bOpenedIdols' then w('J1','use_merFolkMachineKey_merFolkMachineKeySocket') end
    if L'bOpenedIdols' then BotIdols(w) end
  elseif act == 3 then
    if L'bWonGame' then w('Finale','use_winslow') return W end
  end
  return W
end
function BotRoute(from, to)   -- the first step from here to there: a trigger's name, or 'map <place>'
  if from == to then return nil end
  local open = {Beach=true, Dock=true, J5=true}
  local rooms = s(L'sUnlockedMapRooms')
  for k,v in pairs{ui_map_locationVoodooLadys='J8', ui_map_locationX='J13', ui_map_locationMerfolkDoor='J6', ui_map_locationMerfolkMachine='J1', ui_map_locationWindIdol2='J2', ui_map_locationWindIdol3='J3', ui_map_locationWindIdol4='J4'} do
    if string.find(rooms,k) then open[v] = true end
  end
  local names = {[1]='trigger_north',[2]='trigger_east',[3]='trigger_south',[4]='trigger_west'}
  local function links(p)
    local t = {}
    if p == 'Beach' then t[1] = {'trigger_exitDock','Dock'}
    elseif p == 'Dock' then t[1] = {'trigger_exitBeach','Beach'} t[2] = {'trigger_exitJungle', L'bEnteredVoodooLady' and 'map' or 'J5'}
    elseif p == 'Voodoo' then t[1] = {'use_doorJungle','J8'}
    elseif p == 'map' then for k in pairs(open) do t[#t+1] = {'map '..k, k} end
    else
      local _,_,r = string.find(p,'J(%d+)')
      local ex = r and (kPseudoExits or BotExits)[tonumber(r)]
      if ex then for d=1,4 do local n = ex[d] if p == 'J13' and d == 1 then n = nil end if n == -1 then t[#t+1] = {names[d],'map'} elseif n and n > 0 then t[#t+1] = {names[d],'J'..n} end end end
      if p == 'J8' then t[#t+1] = {'use_doorVoodooLadyInterior','Voodoo'} end
    end
    return t
  end
  local q, seen, i = {{from,nil}}, {[from]=true}, 1
  while q[i] do
    local p, first = q[i][1], q[i][2]
    for _,l in ipairs(links(p)) do
      if not seen[l[2]] then
        seen[l[2]] = true
        local f = first or l[1]
        if l[2] == to then return f, l[1] end
        q[#q+1] = {l[2], f}
      end
    end
    i = i + 1
  end
  return nil
end
BotExits = {[1]={[3]=6},[2]={[1]=8,[3]=9,[4]=12},[3]={[1]=10,[2]=7,[4]=9},[4]={[2]=3,[4]=11},[5]={[1]=11,[2]=-1,[4]=7},[6]={[1]=1,[2]=-1,[4]=-1},[7]={[1]=10,[2]=11,[3]=5,[4]=3},[8]={[2]=-1,[4]=12},[9]={[2]=3,[4]=2},[10]={[1]=12,[2]=9,[3]=7,[4]=3},[11]={[2]=4,[3]=5,[4]=7},[12]={[1]=8,[2]=10,[3]=3},[13]={[1]=-1,[3]=-1}}
function BotGuide(acts)   -- the action the story needs, if it can be done here; else the way there
  local here = BotPlace()
  for _,w in ipairs(BotWish()) do
    BotWant = w
    if w.key == 'around' and here == w.place then
      local n = (tonumber(TestKeep('around') or 0) % 4) + 1
      for _,a in ipairs(acts) do if string.find(a.key,'trigger_cal'..n..'$') then TestKeep('around', s(n)) return a end end
    end
    if w.key == 'turn' or w.key == 'tilt' then return {key='lab '..w.key, input=w.key} end
    if w.place == nil or w.place == here then
      for _,a in ipairs(acts) do
        local r = BotTries(a.key)
        if (string.find(a.key,' '..w.key..'$') or a.key == w.key or string.find(a.key,w.key..'$')) and not (r and r.epoch == BotEpoch and r.n >= 12) then return a end
      end
    else
      local step = BotRoute(here, w.place)
      if step then
        for _,a in ipairs(acts) do if string.find(a.key,' '..step..'$') or string.find(a.key,' go '..step..'$') then return a end end
      end
    end
  end
  BotWant = nil
  return nil
end
BotTry = {}      -- action -> {epoch, tries in it, tries in all}
function BotMapPlaces()   -- what is on the map that is up now
  local ok, l = pcall(SceneGetAgents, 'ui_map')
  return ok and l or {}
end
function BotMapPoint(a)   -- where a click on the map hits it; nil: nowhere
  local p = AgentGetScreenPos(a)
  if TestPick(p.x,p.y) == AgentGetName(a) then return p.x, p.y end
end
function BotMapWant()   -- the place on the map that the story needs (its "Map Location - Script"); nil: none
  for _,w in ipairs(BotWish()) do
    local step = w.place and BotRoute('map', w.place)
    local to = step and string.gsub(step,'^map ','')
    local names = {Beach='Beach',Dock='Dock'}
    if to then return names[to] or (string.gsub(to,'^J','FlotsamJungleDay_')) end
  end
end
function BotMap()   -- the island's map: the place gone to least since the story last moved on
  for i=1,40 do Yield() if Game_GetMode() ~= eModeMap then return end end
  local best, bs = nil, nil
  for _,a in ipairs(BotMapPlaces()) do
    local v = nil pcall(function() v = AgentGetProperty(a,'Map Location - Script') end)
    local p = AgentGetScreenPos(a)
    if v and v ~= '' and BotMapPoint(a) then
      local r = BotTries('map '..v)
      local sc = (r and r.epoch == BotEpoch and r.n or 0)*100 + math.min(r and r.all or 0, 9)*5 + math.random()*4
      if bs == nil or sc < bs then best, bs = {agent=a, key='map '..v}, sc end
    end
  end
  local want = BotMapWant()
  if want then
    for _,a in ipairs(BotMapPlaces()) do
      local v = nil pcall(function() v = AgentGetProperty(a,'Map Location - Script') end)
      if v == want then best = {agent=a, key='map '..v} end
    end
  end
  if best then
    BotNote(best.key)
    BotLog('MAP %s', best.key)
    for i=1,900 do   -- (the map takes clicks once it has opened: again every two seconds, as a player does)
      if i % 60 == 1 then
        local x, y = BotMapPoint(best.agent)
        if x then TestInput(768, 0, x, y) for k=1,3 do Yield() end TestInput(768, 1, x, y) else BotRealClick(best.agent) end
      end
      Yield() if Game_GetMode() ~= eModeMap then return end
    end
    BotLog('  the map stayed up')
  else BotLog('  no place on the map can be clicked') for i=1,60 do Yield() end end
end
BotSeen = {}
function BotExamine()   -- the examine view is up: each thing in it once, then out
  for i=1,40 do Yield() if Game_GetMode() ~= eModeExamine then return end end
  local t = {}
  for _,sc in ipairs{'ui_examine','ui_examine.scene'} do
    local ok, l = pcall(SceneGetAgents, sc)
    if ok and type(l)=='table' then for _,a in ipairs(l) do t[#t+1] = a end break end
  end
  for _,a in ipairs(t) do
    if Game_GetMode() ~= eModeExamine then return end
    local u = nil pcall(function() u = AgentGetProperty(a,'Useable - Name') end)
    local ok = Game_IsUseable(a) and not AgentIsHidden(a) and u and u ~= ''
    if ok then
      local k = 'view '..u..' '..AgentGetName(a)
      if (BotSeen[k] or 0) < 2 then
        BotSeen[k] = (BotSeen[k] or 0) + 1
        BotLog('  in the view: %s (%s)', AgentGetName(a), u)
        if not BotRealClick(a) then
          local p = AgentGetScreenPos(a)
          ThreadStart(Examine_OnMouseL, {code=768,type=0,x=p.x,y=p.y,controller=0,agent=a,agentName=AgentGetName(a)})
        end
        for i=1,30 do Yield() end
        for i=1,3000 do if not DialogIsRunning() then break end Yield() end
        BotWatch()
      end
    end
  end
  for i=1,10 do Yield() end
  if Game_GetMode() == eModeExamine then TestInput(769,0,0.5,0.9) Yield() Yield() TestInput(769,1,0.5,0.9) end
  for i=1,60 do Yield() if Game_GetMode() ~= eModeExamine then return end end
  ThreadStart(Examine_OnMouseR, {code=769,type=0,x=0,y=0,controller=0})
end
BotReal, BotFake = 0, 0
function BotClick(a)
  if BotRealClick(a) then BotReal = BotReal + 1 return end
  BotFake = BotFake + 1
  local p = AgentGetScreenPos(a)
  local ev = {code=768,type=0,x=p.x,y=p.y,controller=0,agent=a,agentName=AgentGetName(a)}
  ThreadStart(Game_OnMouseL, ev)
  for i=1,4 do Yield() end
  ThreadStart(Game_OnMouseLUp, {code=768,type=1,x=p.x,y=p.y,controller=0,agent=a,agentName=AgentGetName(a)})
end
function BotActions()
  local t, sc, dlg = {}, BotScene(), Game_GetSceneDialog()
  local items = BotItems()
  for _,a in ipairs(SceneGetAgents(Game_GetScene()) or {}) do
    local nm = AgentGetName(a)
    local ok = Game_IsUseable(a) and not AgentIsHidden(a)
    if ok then pcall(function() ok = AgentGetProperty(a,'Game Selectable') end) end
    if ok then
      local u = nil pcall(function() u = AgentGetProperty(a,'Useable - Name') end)
      if u and u ~= '' then
        local seen = DialogExists(dlg,'use_'..u,true)
        t[#t+1] = {key=sc..' use_'..u, agent=a, rank=seen and 0 or 1}
        for _,i in ipairs(items) do
          local k = 'use_'..i.name..'_'..u
          if DialogExists(dlg,k,true) then t[#t+1] = {key=sc..' '..k, agent=a, item=i, rank=0} end
        end
      end
    end
    if string.find(string.lower(nm),'trigger') then
      local cmd, on, di = nil, true, nil
      pcall(function() cmd = AgentGetProperty(a,'Trigger - Command Enter') end)
      if not cmd or cmd == '' then pcall(function() cmd = AgentGetProperty(a,'Trigger Entered Callback') end) end
      if cmd and string.find(s(cmd),'^Trigger_OnEnter') then cmd = nil end   -- (cameras, chores, music)
      pcall(function() on = AgentGetProperty(a,'Trigger Enabled') end)
      if cmd and cmd ~= '' and on ~= false then t[#t+1] = {key=sc..' go '..nm, agent=a, go=true, rank=2, cmd=cmd} end
    end
  end
  for _,i in ipairs(items) do
    local r = BotTries('examine '..i.name)
    if not r or r.all < 2 then t[#t+1] = {key='examine '..i.name, item=i, look=true, rank=1} end
  end
  local pd = Game_GetPlayerDialog()
  for x,i in ipairs(items) do for y,j in ipairs(items) do if x ~= y then
    local k = 'combine_'..i.name..'_'..j.name
    if (pd and DialogExists(pd,k,true)) or DialogExists(dlg,k,true) then t[#t+1] = {key='combine '..k, item=i, item2=j, rank=0} end
  end end end
  return t
end
function BotTries(k)
  local r = BotTry[k]
  if not r then
    local t = TestKeep('try '..k)
    if t then local _,_,e,n,l = string.find(t,'(%d+) (%d+) (%d+)') r = {epoch=tonumber(e), n=tonumber(n), all=tonumber(l)} BotTry[k] = r end
  end
  return r
end
function BotScore(a)
  local r = BotTries(a.key)
  local n = r and r.epoch == BotEpoch and r.n or 0
  local all = r and r.all or 0
  return n*1000 + a.rank*100 + math.min(all,9)*10
end
function BotNote(key)
  local r = BotTries(key) or {all=0}
  if r.epoch ~= BotEpoch then r.epoch, r.n = BotEpoch, 0 end
  r.n, r.all = r.n+1, r.all+1
  BotTry[key] = r
  TestKeep('try '..key, string.format('%d %d %d', r.epoch, r.n, r.all))
end
function BotDo(a)
  BotNote(a.key)
  local at = '' pcall(function() local q = AgentGetWorldPos(Game_GetPlayer()) at = string.format(' @%.1f,%.1f', q.x, q.z) end)
  BotLog('DO %s%s%s', a.key, at, a.cmd and (' ['..string.gsub(a.cmd,'%s+',' ')..']') or '')
  if a.input then
    local code
    if a.input == 'tilt' then code = L'bLabTableUp' and 40 or 38
    else code = ((BotTurn - (L'nLabTableDir' or 1)) % 4) <= 2 and 39 or 37 end
    local was = s(L'nLabTableDir')..s(L'bLabTableUp')
    TestInput(code,0,0.5,0.5) Yield() Yield() TestInput(code,1,0.5,0.5)
    for i=1,120 do Yield() if s(L'nLabTableDir')..s(L'bLabTableUp') ~= was then break end end
    BotLog('  table %s -> dir %s up %s', a.input, s(L'nLabTableDir'), s(L'bLabTableUp'))
  elseif a.look then
    Inventory_ExamineItem(a.item.id)
  elseif a.item2 then
    local pd, k = Game_GetPlayerDialog(), string.sub(a.key,9)
    if DialogExists(Game_GetSceneDialog(),k,true) then Game_RunSceneDialog(k) else Game_RunPlayerDialog(k) end
  elseif a.go then
    PathAgentTo(Game_GetPlayer(), AgentGetWorldPos(a.agent))
  else
    if a.item then Inventory_ActivateItem(a.item.id) for i=1,3 do Yield() end else pcall(Inventory_ClearActiveItem) end
    local st = L'nLabStation'
    BotClick(a.agent)
    if string.find(a.key,'use_pedalShock$') and L'nLabTableDir' == 4 and not L'bLabTableUp' and (st == 2 or st == 3) then TestKeep('lab shocked '..st,'1') end
  end
  for i=1,6 do Yield() end
end
function BotMain()
  local stuck = 0
  while true do
    local ok = BotIdle(20000)
    BotWatch()
    if not ok then
      stuck = stuck + 1
      BotLog('STUCK %d: mode %s dialog %s pathing %s scene %s', stuck, s(Game_GetMode()), s(DialogIsRunning()), s(PathAgentIsPathing(Game_GetPlayer())), BotScene())
      if stuck > 3 then BotLog('GIVE UP') return end
      BotModeOut()
    else
      stuck = 0
      local acts = BotActions()
      if BotSaved ~= BotEpoch and Game_GetMode() == eModeNavigate then
        BotSaved = BotEpoch
        pcall(function() SaveGame(string.format('%s_%03d.save', BotTag or 'bot', BotEpoch)) end)
      end
      local best = BotGuide(acts)
      if best then BotLog('WANTS %s at %s', BotWant.key, s(BotWant.place)) BotDo(best) else
      for _,a in ipairs(acts) do a.score = BotScore(a) + math.random()*5 if best == nil or a.score < best.score then best = a end end
      if best == nil then BotLog('nothing to do in %s', BotScene()) for i=1,60 do Yield() end
      else BotDo(best) end
      end
    end
  end
end
-- (a location change ends every script thread, these too: script_run --play looks after it and starts them again)
BotBeat, BotBeatSeen = 0, -1
function BotStart()
  ThreadStart(function() while true do Yield() BotFrame = BotFrame + 1 BotBeat = BotBeat + 1 TestKeep('frame', s(BotFrame)) if BotFrame % 30 == 0 then BotWatch() end end end)
  ThreadStart(BotMain)
end
function BotKeepAlive()
  if BotBeat == BotBeatSeen then BotFrame = BotFrame + 30 BotLog('(started again in %s)', BotScene()) BotStart() end
  BotBeatSeen = BotBeat
end
if not BotMore then BotStart() end   -- (BotMore: another file follows, script_run starts it behind that)
