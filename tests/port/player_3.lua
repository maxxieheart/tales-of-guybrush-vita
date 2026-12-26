-- Chapter 3 for the automatic player: given after player.lua (--play tests/port/player.lua --play tests/port/player_3.lua),
-- whose functions it uses; those here take the place of chapter 1's.
BotLogic = {}
BotKeep = {bHintQueued=true, bPickNumber=true, bRunDialog=true, bLoadedSavedGame=true, nTimerBreath=true, nTimerNoogie=true, bMooseDrinking=true,
  nFaceGuyA=true, nFaceGuyB=true, nFaceGuyC=true, nFaceBugA=true, nFaceBugB=true, nFaceBugC=true, nNumNewExpressions=true}   -- (told, but no news: what has been tried stays tried)
local function L(k) local v = nil pcall(function() v = LogicGet(k) end) return v end
local function pos(a) local ok, p = pcall(AgentGetWorldPos, a) return ok and p or nil end
local function has(n) for _,i in ipairs(BotItems()) do if string.lower(i.name) == string.lower(n) then return true end end return false end
function BotStory()   -- the story's switches by name
  local t = {}
  for k,v in string.gmatch(TestLogic(), '([^=\n]+)=([^\n]*)') do t[k] = v end
  return t
end
local function is(k) return BotStory()[k] == 'true' end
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
function BotPlace()
  local n = string.lower(BotScene())
  for _,k in ipairs{{'manateebelly','Belly'},{'manateemouth','Mouth'},{'oceanfloor','Floor'},{'_opensea','Sea'},{'_finale','Finale'},{'voodoolady','Voodoo'},{'prologue','Prologue'}} do
    if string.find(n,k[1]) then
      if k[2] == 'Sea' then local p = pos(Game_GetPlayer()) if p and p.z < -3.6 then return 'Quarter' end end   -- (the upper deck: other things to click there)
      return k[2]
    end
  end
  return n
end
BotLinks = {   -- place -> what leads out of it, and where to
  Mouth={{'use_exit','Belly'}}, Belly={{'use_exit','Mouth'}},
  Sea={{'use_plank','Floor'},{'trigger_command_quarterdeckEnter','Quarter'}}, Quarter={{'trigger_command_quarterdeckExit','Sea'},{'use_locketVoodooLady','Voodoo'}}, Floor={{'use_anchor','Sea'},{'use_seahorseHead_manatee','Belly'}}}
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
BotDate = {'interrogate','grip','weapons'}   -- (what Morgan shall do on her "mission", in this order)
BotQuiz = {'No, thank you','cheques','watch','aquarium','bathroom','thief','declare','television','hot and spicy','map','excellent','sorry','repeat'}   -- (the sea cow's questions, by number)
BotTopic = {'Courtesy','Customs','Emergencies','Getting Around','Emergencies','Emergencies','Customs','Hotels','Hotels','Getting Around','Hotels','Courtesy','Courtesy'}
local function quiz()
  local n = tonumber(BotStory()['#18b85b45ac9e6f62'] or '')
  if n and n >= 1 and BotQuiz[n] then return {BotQuiz[n], '^> '..BotTopic[n], '^> Money', 'Return'} end
  return {'^> '..'Courtesy','pleased'}
end
local function newlywed()   -- whose bride she would be, from the crew list
  local who = BotStory()['#ee2f7bfa3fa1b344'] or ''
  who = string.gsub(who,"[^%a]",'')
  return {who ~= '' and who..'%?' or '^$', 'Choose an answer', 'mating grounds','crew'}
end
local function tactics()
  local n = 1
  for i,t in ipairs{'#8d5a2b0f8f693fb2','#4a4b093375576407'} do if BotDateStep and BotDateStep > i then n = i + 1 end end
  return n
end
function BotWish()   -- what the story needs next: {place, action (one of the game's own), lines to say}
  local W = {}
  local function w(place, key, say)
    if BotPlace() == 'Mouth' and key ~= 'use_mast' and key ~= 'use_ear' and is'#b88afa2b0f1ca06b' then W[#W+1] = {place='Mouth', key='use_gangplank'} end   -- (off the ship first)
    W[#W+1] = {place=place, key=key, say=say}
  end
  local act, here = L'nAct' or 1, BotPlace()
  if act == 1 then
    if not L'bDeCavaDemandsWife' then w('Mouth','use_camp',{'locket','lock picking'}) w('Mouth','walk trigger_dialog_approachDeCava') return W end
    if not L'bNeedSmellingSalts' then w('Mouth','use_morganOutCold') return W end
    if not L'bRevivedMorgan' then
      if has'stinkyEarwax' then w('Mouth','use_stinkyEarwax_morganOutCold') w('Mouth','use_stinkyEarWax_morganOutCold')
      else w('Mouth','use_mast') w('Mouth','use_ear') end
    end
    return W
  end
  if act == 2 then
    if L'bConfrontedMutineers' then w('Belly','use_morgan',{'Your sword','your way'}) return W end
    if L'bVotedIn' or has'cochlea' then
      w('Mouth','use_mast') w('Mouth','use_ear')
      return W
    end
    if not L'bDidFaceOff' then
      w('Belly','use_bugeye',{'vote me','Yes! I'}) return W
    end
    if not has'photoGuybrush' and not L'bGotVoteSantino' then w('Belly','use_photoGuybrush') end
    if is'#ea15469f31eee872' and has'manualTorture' or is'#ea15469f31eee872' and has'manualTortureMembersCover' then w('Belly','use_sphincter3B') end
    -- Santino's vote: Murray gets his body and reads the wrong book
    if not L'bGotVoteSantino' then
      if not L'bUnlockedChest' then w('Belly','use_hook_treasureChest')
      elseif not L'bGotMurray' then w('Belly','use_treasureChest') end
      if has'murray' then
        if is'#f63d322bbde056fe' then w('Belly','use_murray_santino')
        elseif L'bMooseDrinking' then w('Belly','use_sword_santino')
        else w('Belly','use_moose',{'toast','funnel'}) end   -- (he looks away while he drinks)
      end
    end
    -- Noogie's vote: a date for him
    if not L'bGotVoteNoogie' then
      if not has'manualMembers' and not is'#ac5b86147e881025' then w('Belly','use_noogie',{'really use your vote','date with Morgan'})
      elseif is'#04a9f1e6ae137e4a' then w('Belly','use_noogie')
      else w('Belly','use_morgan',function() return {'pretty cute','another "recon','RECON mission','Check for'} end) end
    end
    -- the mug, for the bile that makes a face and opens the way to the island
    if L'bDidFaceOff' then
      if not L'bGotMug' and not has'mug' and not has'mugBile' and not has'mugIchor' then w('Mouth','use_mug') end
      if has'mug' and L'bBileLevelHigh' and pos(Game_GetPlayer()).x > 3 then w('Belly','use_sphincter2B') end   -- (the pool sinks for whoever takes the bridge)
      if has'mugIchor' and L'bBileLevelHigh' then w('Belly','use_mugIchor_bilePool') end
      if has'mug' and L'bBileLevelHigh' then w('Belly','use_mug_bilePool')
      elseif has'mug' and not is'#4862c6985f0724eb' then w('Belly','use_sphincter2A')   -- (the short way has to be known from this end)
      elseif has'mug' then w('Belly','use_noogie',{'Choice beats','up%-tempo'}) end   -- (fast drums raise the pool for a while)
      if has'mugBile' then
        if not L'bUnlockedSphincter' then w('Belly','use_mugBile_sphincter3A') w('Belly','use_mugBile_sphincter1A') end
        if not L'bGotFaceFisheyes' then w('Belly','use_mugBile_painting') end
        if not L'bGotFaceDeCava' then   -- (he drinks it only when he sees badly: the fish eye goes into his glasses)
          if is'#49b570def9593d32' then w('Mouth','use_mugBile_deCava')
          elseif has'monocularFishEye' then w('Mouth','use_monocularFishEye_deCava')
          elseif has'monocular' then w(nil,'combine_fishEyeOfTheManatee_monocular') w(nil,'combine_monocular_fishEyeOfTheManatee')
          else w('Mouth','use_monocular') end
        end
      end
    end
    -- the faces
    if not L'bGotVoteBugeye' then
      if not L'bGotFaceMorgan' then w('Belly','use_morgan',{'ARRR'}) end
      if not L'bGotFaceNoogie' then w('Belly','use_noogie',{'ARRR'}) end
      if not L'bGotFaceMoose' then w('Belly','use_moose',{'ARRR'}) end
      if not L'bGotFaceMonkey' then w('Belly','use_figurehead') end
    end
    if not L'bGotVoteSantino' and is'#8c18ab9e8710e4a9' then
      if has'manualTortureMembersCover' then w('Belly','use_manualTortureMembersCover_murray')
      elseif has'manualTorture' and has'manualMembers' then w(nil,'combine_manualTorture_manualMembers')
      elseif not has'manualTorture' then
        if is'#ea15469f31eee872' then w('Belly','use_ironMonkey') else w('Belly','use_sphincter3A') end
      end
    end
    if is'#ea15469f31eee872' then w('Belly','use_sphincter3B') end
    if not L'bGotVoteBugeye' then w('Belly','use_bugeye',{'face%-off','run you through','a dead man'}) end
    if L'bGotVoteBugeye' and L'bGotVoteNoogie' and L'bGotVoteSantino' then w('Belly','use_bugeye',{'Call a vote','Yes! I'}) end
    return W
  end
  if act == 3 then
    if here == 'Voodoo' then
      local r = BotStory()
      if L'bUnderstandManatee' then w('Voodoo','use_voodooMat')
      elseif is'#affcd4289c7fa603' then w('Voodoo','use_bookManatee') end
      w('Voodoo','use_voodooMat')
      return W
    end
    if here == 'Belly' then
      if not L'bGotTongueOfTheManatee' then
        if has'fish' then w('Belly','use_fish_bongos') end
        if L'bBileLevelHigh' then w('Belly','use_tongueOfTheManatee') end
      end
      w('Belly','use_exitJuice_bilePool')
      return W
    end
    if not L'bEnteredCaveOfLeviathan' then
      w('Floor','use_cave') return W
    end
    if not is'#1f23651255656270' then w('Sea','use_morgan') end
    if not L'bGotFish' and here == 'Sea' then w('Sea','use_fish') end
    if here == 'Sea' or here == 'Quarter' then
      if not L'bBrokeBugeye' then w('Sea','use_bugeye',{'Pretty please','making you talk'}) end
      if not L'bBrokeNoogie' then w('Sea','use_noogie',{'ARRR'}) end
      if not L'bBrokeMoose' then
        if has'sword' then w('Sea','use_sword_murray') else w('Sea','use_morgan',{'borrow your sword'}) end
      end
      if not L'bUnderstandManatee' and has'wrench' then w('Quarter','use_locketVoodooLady') return W end
    end
    if not L'bGotWrench' then w('Floor','use_treasureChest') end
    if not L'bUnderstandManatee' then w('Quarter','use_locketVoodooLady') return W end
    if not L'bGotTongueOfTheManatee' then w('Floor','use_seahorseHead_manatee') return W end
    if not is'#b62c5144ac17affd' then w('Floor','use_tongueOfTheManatee_manatee',quiz)
    else w('Floor','use_cave') end
    return W
  end
  if not L'bEscapedCage' then
    local swung = is'#b257cb8194044c5e'
    if not L'bGaveMorganSword' then
      if swung then w('Finale','use_morgan',{'your cage'}) else w('Finale','use_sword_morgan') end
    elseif not swung then w('Finale','use_ropeGuybrush')
    else w('Finale','use_morgan',{'my cage'}) end
    return W
  end
  if not L'bDeCavaCannonDestroyed' then w('Finale','use_mast') end
  w('Finale','use_seahorseHead_cannon')
  return W
end
BotAlways = {   -- lines right whenever they are offered, whatever was asked for
  function() if L'nAct' == 1 then return newlywed() end end,
  function() if is'#29cd81225b57d84e' or BotPlace() == 'Floor' then return quiz() end end,
  function() if BotPlace() == 'Voodoo' then return {'speak the language of giant','I will hex you','May I have this book'} end end,
  function() if BotPlace() == 'Belly' then return {'Your sword!','your way%.','run you through','a dead man','date with Morgan'} end end,
  function() if BotPlace() == 'Sea' or BotPlace() == 'Quarter' then return {'Okay, got it','cockamamie','raised by giant','strange noises'} end end,
}
function BotLine(t)   -- which of the lines the story wants said; nil: any
  local lists = {}
  local n = 0   -- (Morgan's mission: three of five things, in the right order)
  for _,x in ipairs(t) do for _,p in ipairs{'Check for weapons','Test his grip','Reflex test','Inspect his gums','Slyly interrogate'} do if string.find(x,p) then n = n + 1 end end end
  if n >= 3 then for i,x in ipairs(t) do if string.find(x, BotDate[6-n] or 'weapons') then return i end end end
  local say = BotWant and BotWant.say
  if type(say) == 'function' then say = say() end
  if say then lists[1] = say end
  for _,f in ipairs(BotAlways) do local l = f() if l then lists[#lists+1] = l end end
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
local function clickAt(x, y, code)
  TestInput(784, 0, x, y)
  TestInput(code or 768, 0, x, y) for i=1,3 do Yield() end TestInput(code or 768, 1, x, y)
end
function BotClick(a)   -- only what a player could click: nothing covered by something else, nothing outside the picture
  local n = AgentGetName(a)
  for try=1,3 do
    if BotRealClick(a) then BotReal = BotReal + 1 return true end
    local x, y = reach(a)
    if x then clickAt(x,y) BotReal = BotReal + 1 return true end
    if try == 3 or Game_GetMode() ~= eModeNavigate then break end
    local p, q = pos(a), pos(Game_GetPlayer())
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
function BotNear()   -- what to do in the close-up that is up, in order
  local h = BotPlace()
  if h == 'Mouth' then
    if L'nAct' == 1 and not L'bNeedSmellingSalts' then
      return {is'#7042b7b9e420904e' and 'use_morganWrist' or is'#5b39ca860791821b' and 'use_morganSword' or is'#6a0cbc5d9e0370ce' and 'use_morganBoots' or nil}
    end
    if L'nAct' == 1 and not has'stinkyEarwax' and not L'bRevivedMorgan' then return {'use_stinkyEarwax'} end
    if has'cochlea' then return {'use_cochlea_wound'} end
    return {'use_mastTop'}
  elseif h == 'Quarter' then
    local t = {}
    if L'bUnderstandManatee' then return t end
    if not is'#69ce7534a5c57319' then t[1] = 'use_photoGuybrush_locketPictureSquare'
    elseif not L'bLocketButtonPointingLeft' then t[1] = 'use_wrench_locketButton'
    else t[1] = 'use_locketButton' end
    return t
  elseif h == 'Voodoo' then
    if is'#affcd4289c7fa603' and not L'bUnderstandManatee' then return {} end   -- (the book lies there)
    -- action, actor, target: 1 the broken man, 2 the priestess, 3 the traveller
    local want = {3,1,2}
    if L'bUnderstandManatee' then want = {1,3,2} elseif L'bThreatenedDeSinge' then want = {2,3,1} end
    local cards, slots = {'cardBrokenMan','cardPriestess','cardTraveler'}, {'Action','Actor','Target'}
    for i=1,3 do
      local now = L('nTarotSlotCard'..slots[i]) or 0
      if now ~= want[i] then
        if now ~= 0 then return {'use_'..cards[now]} end   -- (a wrong one lies there: it goes back)
        if has(cards[want[i]]) then return {'use_'..cards[want[i]]..'_slot'..slots[i]} end
        return {'use_'..cards[want[i]]}
      end
    end
    return {'use_bell'}
  end
  return {}
end
function BotCloseUp()
  for i=1,45 do Yield() if Game_GetMode() ~= eModeCloseUp then return end end
  if DialogIsRunning() then return end
  local acts = BotActions()
  for _,k in ipairs(BotNear()) do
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
  clickAt(0.5, 0.5, 769)
  for i=1,60 do Yield() if Game_GetMode() ~= eModeCloseUp then return end end
  if not DialogIsRunning() and Game_GetMode() == eModeCloseUp then BotLog('  (the right button does not leave it)') CloseUp_Exit() end
end
local rows = {{'bStinky','bHooded','bNasty','bBuggedOut'},{'bFisheyed','bLazyeyed','bCrosseyed','bTweaking'},{'bMeanie','bMonkey','bGeezer','bGomer'}}
function BotFace()   -- the face-off: an expression for eyes, nose and mouth; each has to be new
  for i=1,60 do Yield() if Game_GetMode() ~= eModeMiniGame then return end end
  local sea = BotPlace() == 'Sea' or BotPlace() == 'Quarter'
  local by = {}
  for _,a in ipairs(SceneGetAgents('ui_faceoff') or {}) do
    local nm = AgentGetName(a)
    local _,_,n = string.find(nm,'faceoffText(%d+)$')
    if n then by[tonumber(n)] = a elseif nm == 'ui_faceoffGo' then by.go = a end
  end
  local function click(a) return a and (BotRealClick(a) or BotClick(a)) end
  for col=1,3 do
    local pick, any = nil, nil
    for row=1,4 do
      local a = by[(col-1)*4+row]
      local open = a and AgentGetProperty(a,'Game Selectable')
      local key = rows[col][row]
      if open then any = any or a end
      if sea then if key == 'bStinky' or key == 'bCrosseyed' or key == 'bGeezer' then pick = a end
      elseif open and not pick and not L(key) and not L(key..'Bugeye') then pick = a BotLog('  FACE %d: %s', col, key) end
    end
    if not pick then BotLog('  FACE %d: nothing new', col) end
    click(pick or any)
    for i=1,120 do Yield() end   -- (no click is taken while the grimace plays)
  end
  if not click(by.go) then BotLog('  (no way to say go)') end
  for i=1,90 do Yield() if Game_GetMode() ~= eModeMiniGame then return end end
end
local out1 = BotModeOut1 or BotModeOut
BotModeOut1 = out1
function BotModeOut()
  local m = Game_GetMode()
  if m == eModeCloseUp then return BotCloseUp() end
  if m == eModeMiniGame then return BotFace() end
  return out1()
end
