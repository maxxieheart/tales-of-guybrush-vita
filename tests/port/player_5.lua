-- Chapter 5 (Rise of the Pirate God) for the automatic player: given after player.lua and player_late.lua.
BotKeep = {bHintQueued=true, bGhost=true, bParrotsOnSign=true, bTedDistracted=true, bKevinDistracted=true, bSeaweedSwaying=true, fTimerSeaweed=true,
  bTedSwipedItem=true, nCurrentStation=true, nLastStation=true, nVoodooTopics=true, nBanangClicks=true}
local L, has, is = BotL, BotHas, BotIs
local names = {crossroadsgateway='Gateway', crossroadscenter='Center', crossroadsswordfight='Sword', crossroadsthievesden='Den', crossroadstreasurehunt='Hunt',
  oceanraft='Raft', oceanfloor105='Floor', flotsamclub41105='Club', flotsamtownjail='Jail', flotsamjunglenightclearing='Clearing', oceanshiplechuck='Ship', finale='Finale'}
local scripts = {Gateway='CrossroadsGateway', Center='CrossroadsCenter', Sword='CrossroadsSwordfight', Den='CrossroadsThievesDen', Hunt='CrossroadsTreasureHunt'}
function BotPlace()
  local n = string.gsub(string.gsub(string.lower(BotScene()),'^adv_',''),'%.scene$','')
  local p = names[n] or n
  if p == 'Sword' then   -- (Morgan and Bill are up on the ship, reached by its mast)
    local on = false pcall(function() on = AgentGetProperty(AgentFind('obj_boom'),'Game Selectable') end)
    if on then return 'Deck' end
  end
  return p
end
local function links()
  local late = (L'nAct' or 0) > 1
  BotLinks = {map={}, Sword={{'use_mast','Deck'}}, Deck={{'use_boom','Sword'}}, Gateway={}, Center={}, Den={}, Hunt={}}
  for p in pairs(scripts) do
    table.insert(BotLinks.map, {'map '..p, p})
    table.insert(BotLinks[p], {'use_boat','map'})
  end
  if late then
    table.insert(BotLinks.Gateway, {'use_rip','Raft'})
    table.insert(BotLinks.Sword, {'use_rip','Club'})
    table.insert(BotLinks.Hunt, {'use_rip','Clearing'})
    BotLinks.Raft = {{'use_exit','Floor'},{'use_rip','Gateway'}}
    BotLinks.Floor = {{'use_exit','Raft'}}
    BotLinks.Club = {{'use_rip','Sword'}}
    BotLinks.Clearing = {{'use_rip','Hunt'}}
    BotLinks.Jail = {{'use_hole','Club'}}
  end
end
function BotWish()
  links()
  local W, here, act = {}, BotPlace(), L'nAct' or 0
  local function w(place, key, say) W[#W+1] = {place=place, key=key, say=say} end
  local function machine() w('Gateway','use_dollar_grogMachine') w('Gateway','use_grogMachine') return W end
  if act == 0 then
    if not has'dirt' and not has'coins' and not L'bUsedDirtOnBoat' then w('Gateway','use_dirt')
    elseif has'coins' then w('Gateway','use_coins_ferryman')
    elseif has'dollar' then return machine()
    elseif L'bFerrymanDistracted' then w('Gateway','use_jarTips')
    else w('Gateway','use_dirt_boat') end
    return W
  end
  if act == 1 then
    if here == 'Den' and is'#665ec672df889d43' then   -- (the dog is in the scrolls: caught at something else, one is shown out, and it follows)
      if L'bTedDistracted' then w('Den','use_pilePeglegs') else w('Den','use_ted',{'What are all these things'}) end
      return W
    end
    if not L'bHeardAboutChest' then w('Center','use_galeb',{'What did you say your name','Has anyone ever been able','What are you doing here'}) return W end
    if not L'bGotPhoto' and has'dollar' then w('Center','use_dollar_galeb') return W end
    if not L'bGotBone' then w('Hunt','use_skull') return W end
    if not L'bGotAnchor' then
      if here == 'Hunt' and L'bKevinDistracted' then w('Hunt','use_anchor') else w('Hunt','use_kevin',{'how the treasure hunt works'}) end
      return W
    end
    if not L'bGotJarTips' and not has'jarTips' then w('Gateway','use_jarTips') return W end
    if not L'bGotDog' then w('Gateway','use_bone_dog') return W end
    if not L'bGotGrog' then return machine() end
    if not L'bGotSock' and not has'sock' then w('Den','use_sock') return W end
    if not is'#06cee19ebd9e569b' then w(nil,'combine_dog_sock') return W end
    if not L'bDogFoundChest' then w('Hunt','use_dog_x') return W end
    if not L'bGotChest' then w('Center','use_sock_galeb') return W end
    if not L'bTedOpenedChest' then w('Den','use_chest_ted') return W end
    if not L'bDogSwipedSpell' then
      if here == 'Den' and L'bTedDistracted' then w('Den','use_dog_pileScrolls') else w('Den','use_ted',{'What are all these things'}) end
      return W
    end
    if not L'bGotSpellCrossroads' then w('Hunt','use_dog_x') return W end
    if not L'bCrossroadsHasAnchor' then w('Center','use_anchor_crossroadsCenter') return W end
    if not L'bCrossroadsHasDog' then w('Center','use_dog_crossroadsCenter') return W end
    if not L'bCrossroadsHasGrog' then w('Center','use_grog_crossroadsCenter') return W end
    if not L'bWonSwordfight' then
      if has'sword' then w('Deck','use_sword_morgan') else w('Deck','use_sword') w('Deck','use_morgan') end
      return W
    end
    if not is'#3d84de77c128ae51' then w('Deck','use_spellCrossroads_morgan',function() return is'#3d84de77c128ae51' and {'That\'s enough'} or {'Sacrifice'} end) return W end
    w('Deck','use_morgan',{'some kind of sacrifice'})
    return W
  end
  if act == 2 then
    if here == 'Ship' then
      if L'bZombie' then w('Ship','use_leChuck') end
      w('Ship','use_cutlass') return W
    end
    if L'bZombie' then
      if here == 'Jail' then w('Jail','use_hole') w('Jail','use_poster') else w('Center','use_rip') w('Center','walk rip') end
      return W
    end
    if L'bGhost' == false then   -- in the old body, for as long as it lasts
      if here == 'Jail' then
        if not L'bGotDiary' then w('Jail','use_brick')
        elseif has'diary' and not is'#742528e1ff57221e' then w(nil,'examine diary')
        elseif L'bBugeyeInjail' and not L'bGotMug' then w('Jail','use_mug')
        elseif has'rootBeer' or has'rootbeer' then w('Jail','use_rootBeer_gumChewed') w('Jail','use_rootbeer_gumChewed')
        else w('Jail','use_hole') w('Jail','use_poster') end
      end
      if here == 'Jail' or here == 'Club' then return W end
    end
    if not L'bReleasedLocket' then
      if L'bSeaweedSwaying' and here == 'Floor' then   -- (frightened it shuts; left alone it opens again: then, under the locket)
        if not is'#7922b4c79480e058' then w('Floor','use_clam') elseif is'#d7779ad74cc27511' then w('Floor','use_signEsponjaGrande') else w('Floor','wait') end
      elseif L'bLoveLetterOnOceanFloor' then w('Floor','walk trigger_dialog_anemone',{'dropped a note'})
      elseif L'bTalkedToAnemone' then w('Raft','use_winslow',{'sign of affection','another poem'})
      else w('Floor','walk trigger_dialog_anemone',{'come out','need your help','Are you okay'}) end
      return W
    end
    if not is'#ef3ff3103f2ecac4' then
      if has'photo' then w('Raft','use_photo_locket') elseif has'dollar' then w('Gateway','use_dollar_galeb') w('Center','use_dollar_galeb') else w('Gateway','use_jarTips') end
      return W
    end
    if L'bGotDiary' and not L'bBugeyeInjail' then w('Club','use_bugeye',{'get out of the Manatee','out on the tongue','Rode a mer'}) return W end
    if L'bGotMug' and not L'bGotRootBeer' then w('Club','use_grindstump',{'BOO'}) return W end
    w('Raft','use_winslow',{'pushing the button on that locket for your'})
    return W
  end
  if here == 'Finale' then
    local st, last = L'nCurrentStation', L'nLastStation'
    if st == 2 then
      if not L'bUnlockedGate' then w('Finale','use_hook_sail')
      elseif L'bBuiltSeesaw' then w('Finale','use_hook_ropeCrowsNest') end
    elseif st == 3 then
      if has'keys' then w('Finale','use_keys_gate')
      elseif not L'bUnlockedGate' and not is'#be35f2e12954be3e' then w('Finale','use_elaine',{'^Attack'}) end
    elseif st == 4 then
      if not has'keys' then w('Finale','use_keys') end
    elseif st == 5 then
      if not L'bBuiltSeesaw' then
        if has'door' then w('Finale','use_door_barrel') elseif L'bUnlockedGate' then w('Finale','use_doorBroken') end
      elseif last == 6 then
        if not is'#e527ef8ba89ef1c5' then w('Finale','use_elaine',{'Light the cannon'}) else w('Finale','use_doorBroken') end
      end
    elseif st == 8 then
      if L'bClosedCrossroads' then w('Finale','use_ring_crossroadsCenter') else w('Finale','use_shredOfLife_rip') end
    end
    if #W == 0 then w('Finale','wait') end
    return W
  end
  if here == 'Jail' then
    if L'bGotSpellSenses' and not L'bGotGum' then w('Jail','use_gumStalactite') return W end
    w('Jail','use_hole') w('Jail','use_poster')
    return W
  end
  if not L'bGotSpellSenses' then w('Gateway','use_menu_galeb') return W end
  if here == 'Clearing' and not is'#995313351727e059' then w('Clearing','use_seagull') end
  local function into(name, done, get)   -- into the sponge with it
    if is(done) then return end
    if has(name) then if here == 'Center' then w('Center','use_'..name..'_sponge') else W.last = true end return end
    get()
  end
  into('deodorant','#865cd948ce7bd867', function() w('Raft','use_deodorant') end)
  into('jarParrots','#3a0662c2928d704b', function()
    if has'parrots' then w(nil,'combine_jarTips_parrots')
    elseif not has'jarTips' then w('Gateway','use_jarTips')
    elseif not has'fishnet' then w('Floor','use_fishnet')
    elseif here == 'Hunt' and L'bParrotsOnSign' then w('Hunt','use_fishnet_parrots')
    else w('Hunt','use_x') end
  end)
  into('feather','#038ea6b9937313e6', function() w('Clearing','use_feather') end)
  into('secret','#f5315c6d9d7ac184', function()
    if is'#24ace5120172f9f0' then w('Den','use_secret')
    elseif has'buckle' then w('Den','use_buckle_ted')
    else w('Clearing','use_hook_chest') end
  end)
  into('blindfold','#5d4ff9a1e3f6a2a3', function() w('Club','use_blindfold') end)
  into('gum','#45faca6b6b5f526a', function() w('Club','use_grindstump',{'Take me to jail'}) end)
  if #W == 0 and W.last then w('Center','arrive') end
  return W
end
BotLines = {'I surrender','some ways you are stronger','Negative one','taught you everything','people say that about you','You run that fast','all woman'}
function BotNear()
  if BotPlace() ~= 'Gateway' then return {} end
  if not L'bEscapedGrave' then return {'use_dirt'} end
  if is'#25d86718940337b8' then return L'bGotCoins' and {'use_buttonGrog'} or {'use_buttonChange'} end
  if not L'bGotCoins' or not L'bGotGrog' and L'nAct' > 0 then return {'use_dollar_moneySlot'} end
  return {}
end
function BotMapWant()
  for _,x in ipairs(BotWish()) do
    local step = x.place and BotRoute('map', x.place)
    if step then return scripts[string.gsub(step,'^map ','')] end
  end
end
function BotMini()   -- making faces: the smelly eyes, the twitching mouth and the mean face frighten Bugeye (any three do for Grindstump)
  for i=1,60 do Yield() if Game_GetMode() ~= eModeMiniGame then return end end
  for _,n in ipairs{'ui_faceoffText1','ui_faceoffText8','ui_faceoffText9','ui_faceoffGo'} do
    local a = AgentFind(n)
    local ok = a and BotRealClick(a)
    BotLog('  FACE %s%s', n, ok and '' or ' (cannot be clicked)')
    for i=1,240 do Yield() if Game_GetMode() ~= eModeMiniGame then return end end
  end
end
local guide = BotGuide1 or BotGuide
BotGuide1 = guide
function BotGuide(acts)
  local x = BotWish()[1]
  if x and x.key == 'wait' then BotWant = x return {key='wait'} end
  return guide(acts)
end
local act = BotDo1 or BotDo
BotDo1 = act
function BotDo(a)
  if a.key ~= 'wait' then return act(a) end
  for i=1,5 do Yield() end
end
