-- Chapter 2 for the automatic player: given after player.lua (--play tests/port/player.lua --play tests/port/player_2.lua),
-- whose functions it uses; those here take the place of chapter 1's.
BotLogic = {}
BotKeep = {nShipStation=true, nFishJokeIndex=true, iNumStepsWithMeltedPyrite=true, bPickNumber=true, bRunDialog=true, bLoadedSavedGame=true, bHintQueued=true,
  iEnterDir=true, bEnteringFromMap=true, strMapName=true}   -- (told, but no news: what has been tried stays tried)
local function L(k) local v = nil pcall(function() v = LogicGet(k) end) return v end
local function pos(a) local ok, p = pcall(AgentGetWorldPos, a) return ok and p or nil end
local function has(n) for _,i in ipairs(BotItems()) do if i.name == n then return true end end return false end
function BotStory()   -- the story's switches by name
  local t = {}
  for k,v in string.gmatch(TestLogic(), '([^=\n]+)=([^\n]*)') do t[k] = v end
  return t
end
function BotWatch()   -- what changed in the story since the last look
  local first = not TestKeep('story')
  TestKeep('story','1')
  for k,v in pairs(BotStory()) do
    local was = TestKeep('story '..k)
    if v ~= was then
      if not first then BotLog('STORY %s = %s', k, v) if not BotKeep[k] then BotNext() end end
      TestKeep('story '..k, v)
    end
  end
  local h = ''
  for _,i in ipairs(BotItems()) do h = h..' '..i.name end
  if h ~= BotHeld then BotLog('HOLDS%s', h) BotHeld = h TestKeep('held', h) BotNext() end
end
function BotPlace()
  local n = BotScene()
  local _,_,r = string.find(n,'spoonJungleSunset(%d+)')
  if r then return 'S'..r end
  if string.find(n,'islandSpinner') then
    local p = pos(Game_GetPlayer())
    if p.y > 5.5 then return 'BaitShop' end
    if p.y > 2.6 then return 'Throne' end
    if p.y > 0.55 and p.x > 14 and p.z < -15 then return 'Ship' end
    return 'Spinner'
  end
  for _,k in ipairs{{'islandRoe','Roe'},{'islandBrillig','Brillig'},{'BoulderBeach','Boulder'},{'IsleOfEwe','Ewe'},{'_prologue','Deck'},{'_opensea','OpenSea'},{'_mcgillicutty','McG'},{'_finale','Finale'},{'blockade','Blockade'}} do
    if string.find(string.lower(n),string.lower(k[1])) then return k[2] end
  end
  return n
end
BotLinks = {   -- place -> what leads out of it, and where to
  Deck={{'use_map','BigMap'}}, Brillig={{'use_rowboat','BigMap'}}, Boulder={{'use_rowboat','BigMap'}}, Ewe={{'use_rowboat','BigMap'}},
  BigMap={{'map BrilligIsland','Brillig'},{'map BoulderBeachIsland','Boulder'},{'map IsleOfEwe','Ewe'},{'map SpinnerIsland','Spinner'},{'map ShipBattle','McG'}},
  SmallMap={{'map RoeIsland','Roe'},{'map SpoonJungleSunset_1','S1'},{'map SpinnerIsland','Spinner'},{'map Blockade','Blockade'}},
  Spinner={{'trigger_command_enterThroneRoom','Throne'},{'trigger_command_enterBaitShop','BaitShop'},{'trigger_command_enterShip','Ship'},{'use_raft','SmallMap'}},
  Throne={{'trigger_command_exitThroneRoom','Spinner'}}, BaitShop={{'trigger_command_exitBaitShop','Spinner'}},
  Ship={{'trigger_command_exitShip','Spinner'},{'use_map','BigMap'}}, Roe={{'use_raft','SmallMap'}}, OpenSea={{'use_map','BigMap'}}, McG={{'use_map','BigMap'}},
  S1={{'use_raft','SmallMap'},{'trigger_north','S5'}}, S2={{'trigger_north','S12'},{'trigger_west','S3'}}, S3={{'trigger_east','S2'}},
  S4={{'trigger_north','S7'},{'trigger_west','S5'}}, S5={{'trigger_east','S4'},{'trigger_south','S1'},{'trigger_west','S6'}},
  S6={{'trigger_east','S5'},{'trigger_north','S9'},{'trigger_south','S12'}}, S7={{'trigger_south','S4'},{'trigger_west','S8'}},
  S8={{'trigger_east','S7'},{'trigger_west','S9'}}, S9={{'trigger_east','S8'},{'trigger_north','S10'},{'trigger_south','S6'}},
  S10={{'trigger_south','S9'},{'trigger_west','S11'}}, S11={{'trigger_east','S10'}}, S12={{'trigger_north','S6'},{'trigger_south','S2'}}}
function BotRoute(from, to)   -- the first step from here to there
  if from == to then return nil end
  local q, seen, i = {{from,nil}}, {[from]=true}, 1
  while q[i] do
    for _,l in ipairs(BotLinks[q[i][1]] or {}) do
      if not seen[l[2]] and not (q[i][1] == 'Ship' and l[1] == 'use_map' and L'bMastCracked') then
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
function BotWish()   -- what the story needs next: {place, action (one of the game's own), lines to say}
  local W = {}
  local function w(place, key, say)
    W[#W+1] = {place=place, key=key, say=say}
    if place == 'BaitShop' then W[#W+1] = {place=place, key='trigger_anemoneShop'} end   -- (she comes when one stands there)
  end
  local function is(k) return BotStory()[k] == 'true' end
  local here = BotPlace()
  if here == 'Deck' then
    if L'bWonSwordFight' then w('Deck','use_map') return W end
    local st = L'nShipStation'
    if st == 1 and not L'bCutRope' and has'hook' then w('Deck','use_knot')
    elseif st == 3 and not has'hook' then w('Deck','use_hook')
    elseif st == 3 and is'#5443f824870b69ee' then w('Deck','use_seagull')
    elseif st == 4 and L'bCutRope' and not is'#5443f824870b69ee' then w('Deck','use_shipWheel')
    elseif st == 4 and has'hook' and not L'bCutRope' then w('Deck','use_hook_cable') end
    w('Deck','use_morgan')
    return W
  end
  if L'nAct' == 1 or L'nAct' == nil then
    if has'fishEye' and has'eyeOfTheManatee' then w(nil,'combine_fishEye_eyeOfTheManatee') end
    if has'fishEyeOfTheManatee' and has'paperBookTitle' and not is'#194f8ccdd38541a9' then w(nil,'combine_fishEyeOfTheManatee_paperBookTitle') end
    if not L'bGotRing' then w('Spinner','walk trigger_dialog_meetElaine') w('Spinner','trigger_command_enterThroneRoom') end
    if not L'bGotFishEye' then w('Spinner','use_statueSmall') end
    if not L'bGotCouponTransit' then w('Throne','use_merLeader',function() return is'#1dbbfb5f5a7948b7' and {'raft ride'} or {'raft ride','cure','ummoning'} end) end
    if L'bMastCracked' then w('BaitShop','use_anemone',{'mast repaired','patch','full','again'}) end
    if not L'bGotBucket' then w('BaitShop','use_bucket') end
    if L'bHasCouponTransit' then w('Spinner','use_couponTransit_anemone') end
    -- the fish: a paper in a singing manatee, a book, a coupon in the book, the bait for the fishing well
    if not L'bGotPaperBookTitle' then w('Roe','use_locketVoodooLady_manateeToy') end
    if is'#194f8ccdd38541a9' and not L'bGotBookFish' then w('Spinner','use_paperBookTitle_tetra') w('Spinner','trigger_tetra') end
    if has'bookFish' and not L'bGotCouponSpecial' then w(nil,'examine bookFish') end
    if has'couponSpecial' then w('BaitShop','use_couponSpecial_anemone') end
    if has'baitGlowy' then w('S4','combine_baitGlowy_hook') end
    -- the turtle: LeChuck needs a pearl for his half of the key
    if not L'bGotSummoningTurtle' then
      if here == 'S3' then w('S3','use_toolPry') w('S3','trigger_east') end
      if not L'bGotCouponOyster' then w('S11','use_couponOyster')
      elseif has'couponOyster' then w('BaitShop','use_couponOyster_anemone')
      elseif has'baitOyster' then w(nil,'examine baitOyster')
      elseif has'pearl' then w('S11','use_pearl_leChuck')
      elseif not L'bLeChuckHasKey' then w('S11','use_leChuck',{'carrying','^Use','claw','pearl'})
      elseif not L'bLeChuckUsedKey' then w('S11','use_leChuck',{'^Use','[Kk]ey','clamshell'})
      elseif not L'bMerfolkDisplayOpen' then w('S11','use_merFolkMachineKey_clamshell')
      elseif not L'bFellOffCliff' then
        if not has'toolPry' then w('S11','use_toolPry') end
        if not L'bTriedToPryTurtle' then w('S11','use_toolPry_summoningTurtle') end
        w('S11','use_toolPry_leChuck') w('S11','use_leChuck',{'Turtle'})
      end
    end
    -- the sea horse: the parrot goes into the chest and tells where it was buried
    if not L'bGotSummoningSeahorse' then
      if L'bTreasureBuried' and has'pyriteParrot' then w('S1','use_trenchfoot',{'9 times out of','first place','dig'})   -- (without the parrot in it)
      elseif L'bTreasureBuried' then w('Brillig','walk trigger_dialog_treasure')
      elseif L'trenchfootFacing' == 'Away' and L'hardtackFacing' == 'Away' then w('S1','use_pyriteParrot_chestTreasure')
      elseif has'pyriteParrot' then
        w('S1','use_trenchfoot',function() return L'bAskedPiratesAboutArgument' and {'staring contest','fair way','cooperat','behind','babies','distraction'} or {'What are you'} end)
      end
    end
    if L'bGotSummoningSeahorse' and L'bGotSummoningTurtle' and L'bGotSummoningFish' then w('Throne','use_elaine') w('Throne','use_merLeader') end
    return W
  end
  if not L'bRescuedElaine' then w('Spinner','use_statueFallen') w('Spinner','use_elaine') return W end
  if not L'bLeChuckLeftForBlockade' then
    if not L'bGotControlHotTub' then w('Throne','use_controlHotTub') end
    if has'bucket' and not has'bucketCoals' then w('Spinner','use_bucket_coals') end
    if has'summoningTurtleFake' then w('S7','use_summoningTurtleFake_leChuck')
    elseif L'bDroppedMeltedPyriteOffCliff' then w('S3','use_toolPry_summoningTurtleFake') w('S3','use_summoningTurtleFake')
    elseif has'bowlMelted' then w('S11','use_bowlMelted_cliffEdge')
    elseif has'bowlHardened' then w('S8','use_bowlHardened_spoonJungleBarbecue')
    else
      if has'bucketCoals' then w('S8','use_bucketCoals_spoonJungleBarbecue') end
      if has'controlHotTub' then w('S8','use_controlHotTub_spoonJungleBarbecue') end
      if not is'#eb1573e4dfcf49d' and not is'#0eb1573e4dfcf49d' then w('S8','use_controlHotTub') end
      w('S8','use_pyriteParrot_spoonJungleBarbecue')
    end
    return W
  end
  if not L'bGotPastBlockade' then w('Blockade','use_ocean') return W end
  if not L'bDefeatedMcGillicutty' then   -- his cannon breaks the mast; one of rubber would send the ball back
    local insult = {'poxes on','so ugly','PUTTY','chamber pot','patterned poser','feelin','mama','your face','assessment','dead mother','body parts','that green','threat'}
    if here == 'McG' and not L'bMastCracked' then w('McG','use_mcGillicutty',insult)
    elseif L'bMastRubber' or not L'bMastCracked' then w('McG','use_mcGillicutty',insult)
    elseif L'bRubberTreeFallen' then w('BaitShop','use_anemone',{'mast'})
    elseif is'#c343c98bd80c8e8a' then w('Brillig','use_rubberTree') w('Brillig','use_toolPry_rubberTree')   -- (its roots are dug free)
    else w('Brillig','use_trenchfoot',{'find the treasure','out by the tree','leave you guys'}) end
    return W
  end
  if not L'bGotSummoningBall' then w('Throne','use_merLeader') else w('Spinner','use_summoningBall_ocean') end
  return W
end
function BotLine(t)   -- which of the lines the story wants said; nil: any
  local say = BotWant and BotWant.say
  if type(say) == 'function' then say = say() end
  if not say then return nil end
  for _,p in ipairs(say) do
    local best, bi = nil, nil
    for i,x in ipairs(t) do if string.find(x,p) then local c = tonumber(TestKeep('said '..x) or 0) if best == nil or c < best then best, bi = c, i end end end
    if bi and best < 15 then return bi end
  end
end
function BotMapPlaces()
  for _,sc in ipairs{'ui_mapIslandsJerkbait','ui_mapGulfMelange'} do
    local ok, on = pcall(SceneIsActive, sc)
    if ok and on then BotMapName = sc return SceneGetAgents(sc) or {} end
  end
  return {}
end
function BotMapPoint(a)   -- (islands: their middle is not where they show)
  local n = AgentGetName(a)
  if AgentIsHidden(a) then return nil end
  local p = AgentGetScreenPos(a)
  if TestPick(p.x,p.y) == n then return p.x, p.y end
  for y=0.1,0.9,0.05 do for x=0.05,0.95,0.05 do if TestPick(x,y) == n then return x, y end end end
end
function BotMapWant()
  local on = BotMapName == 'ui_mapGulfMelange' and 'BigMap' or 'SmallMap'
  for _,w in ipairs(BotWish()) do
    local step = w.place and BotRoute(on, w.place)
    if step then BotLog('  (the map: %s for %s at %s)', step, w.key, w.place) return (string.gsub(step,'^map ','')) end
  end
end
local acts1 = BotActions1 or BotActions
BotActions1 = acts1
function BotActions()   -- and the places where a talk begins by itself
  local t = acts1()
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
  for y=0.06,0.96,0.045 do for x=0.03,0.98,0.035 do
    local h = TestPick(x,y)
    if h == n or (h and h ~= '' and u and useName(h) == u) then return x, y end
  end end
end
function BotClick(a)   -- only what a player could click: nothing covered by something else, nothing outside the picture
  local n = AgentGetName(a)
  for try=1,3 do
    if BotRealClick(a) then BotReal = BotReal + 1 return end
    local x, y = reach(a)
    if x then
      TestInput(784, 0, x, y)
      TestInput(768, 0, x, y) for i=1,3 do Yield() end TestInput(768, 1, x, y)
      BotReal = BotReal + 1 return
    end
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
