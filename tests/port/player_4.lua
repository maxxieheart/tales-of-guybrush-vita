-- Chapter 4 (The Trial and Execution of Guybrush Threepwood) for the automatic player: given after player.lua and player_late.lua.
BotKeep = {bHintQueued=true, nRugSteps=true, iCurrentPseudoroom=true, iEnterDir=true, iExitDir=true, bInJail=true, sCurrentWitness=true, bEnteredLairRoom=true,
  bMapTopFolded=true, bMapBottomFolded=true, bGrindstumpPoxed=true, bHardtackAway=true, bFallFromSky=true}
local L, has, is = BotL, BotHas, BotIs
local names = {flotsamcourtroom='Court', flotsamtownbeach104='Beach', flotsamtowndock104='Dock', flotsamclub41='Club', flotsammarquisinterior104='Lab'}
function BotPlace()
  local n = string.gsub(string.gsub(string.lower(BotScene()),'^adv_',''),'%.scene$','')
  local _,_,r = string.find(n,'_pseudo(%d+)')
  return r and 'J'..r or names[n] or n
end
local folds = {'bMapTopLeftFolded','bMapTopRightFolded','bMapBottomLeftFolded','bMapBottomRightFolded'}
local function paths()   -- the jungle's paths: N, E, S, W; the folded menu joins them another way
  local tl, tr, bl, br = L(folds[1]), L(folds[2]), L(folds[3]), L(folds[4])
  local x = {[1]={[3]=12},[2]={[1]=10,[3]=9},[3]={},[4]={[4]=13},[5]={[1]=11,[2]='map',[4]=7},[6]={[4]=12},[7]={[1]=10,[2]=11,[3]=5,[4]=10},[8]={[2]='map',[4]=9},
    [9]={[1]=8,[2]=2,[4]=11},[10]={[1]=12,[2]=2,[3]=7,[4]=7},[11]={[2]=9,[3]=5,[4]=7},[12]={[1]=1,[3]=10},[13]={[1]=4}}
  if tr then
    x[2][1], x[10][2] = nil, nil
    if br then x[2][3], x[3][2] = 3, 2 end
    if bl and tl then x[3][1], x[4][4] = 4, 3 end
  elseif br then x[2][3] = nil end
  if br then x[9][2], x[2][4] = 2, 9 end
  if bl then x[13][1] = 5 if not tl then x[4][4] = nil end end
  return x
end
local sides = {'trigger_north','trigger_east','trigger_south','trigger_west'}
local function links()
  BotLinks = {
    Beach={{'trigger_exitDock','Dock'},{'use_club41Door','Club'}}, Club={{'use_doorBeach','Beach'}},
    Dock={{'trigger_exitBeach','Beach'},{'trigger_exitJungle','map'},{'use_deSingeDoor','Lab'}}, Lab={{'use_stairs','Dock'}},
    map={{'map Dock','Dock'},{'map J5','J5'}}, Court={}}
  for r,x in pairs(paths()) do
    local t = {}
    for d=1,4 do if x[d] == 'map' then t[#t+1] = {sides[d],'map'} elseif x[d] then t[#t+1] = {sides[d],'J'..x[d]} end end
    BotLinks['J'..r] = t
  end
  if L'bFireflyPathsVisible' then table.insert(BotLinks.J12, {'use_fireflyTrail','J6'}) end
end
local function witness() return L'sCurrentWitness' or '' end
function BotWish()   -- what the story needs next: {place, action (one of the game's own), lines to say}
  links()
  local W, here = {}, BotPlace()
  local act = L'nAct' or 1
  local function w(place, key, say, deed)
    if act == 1 and here ~= 'Court' and place == 'Court' then
      if here == 'Beach' and L'bInJail' then W[#W+1] = {place='Beach', key='use_hardtack', say={'return to court'}}
      else W[#W+1] = {place='Beach', key='use_courthouseDoor', say={'return to court'}} end
    elseif act == 1 and here == 'Court' and place and place ~= 'Court' then
      W[#W+1] = {place='Court', key='use_'..string.lower(witness() ~= '' and witness() or 'grindstump'), say={'recess','no more questions','no more use'}}
      if witness() ~= '' then local n = witness() W[#W].key = 'use_'..string.lower(string.sub(n,1,1))..string.sub(n,2) end
    elseif here == 'Beach' and L'bInJail' and place then W[#W+1] = {place='Beach', key='use_hardtack', say={'my lawyer','break out of here','see my lawyer'}}
    else W[#W+1] = {place=place, key=key, say=say, deed=deed} end
  end
  local function stand(n, line, key, say)   -- the witness into the box, and then this
    if here == 'Court' then
      if witness() == n then return w('Court', key, say) end
      if witness() ~= '' then return w('Court', 'use_'..string.lower(string.sub(witness(),1,1))..string.sub(witness(),2), {'no more questions','no more use'}) end
    end
    w('Court', 'use_grindstump', {line, 'Call a witness'})
  end
  if act == 1 then
    if L'bServedElaine' then w('Court','use_sponge') w('Court','use_elaine',{'think about my next move'}) return W end
    if L'bElaineInClub' then
      if is'#3de819d489340dd1' then w('Club','use_elaine',{'tuckle%-bear'}) w('Club','use_morgan')
      elseif is'#4491f725082a0ccc' then
        if L'bBarFightOnBuffet' then w('Club','use_sugarSack') end
        w('Club','use_summons_dartboard')
      elseif not L'bBarFightOnBuffet' then w('Club','use_krebbs',{'did it hurt'})
      else
        w('Club','use_sugarSack')
        if has'recipeTunaColada' then w('Club','use_recipeTunaColada_grindstump')
        elseif has'recipePhuzzyNostril' then w('Club','use_recipePhuzzyNostril_grindstump')   -- (back to the bar with them: a puddle, and in it the third recipe)
        else w('Club','use_recipeTunaColada') w('Club','use_puddle') w('Club','use_recipePhuzzyNostril') end
      end
      return W
    end
    if not L'bWonHardtackCase' then stand('Hardtack','Bailiff Hardtack','use_hardtack',{'big fat lie','lying','LIE','lie'}) return W end
    if not L'bGotCourtSketch' then stand('Krebbs','Bosun Krebbs','use_krebbs',{'no more questions'}) return W end
    -- D'Oro: a glass eye that has seen the Pox, for his map
    if not L'bWonDoroCase' and not L'bGotMapDoro' then
      if L'bGotGlassEye' and not L'bEyeIsPoxed' and here == 'Court' and witness() == '' then
        if L'bGrindstumpPoxed' then w('Court','use_glassEye_grindstump') else w('Court','use_grindstump',{'I object','change of venue','ex post facto'}) end
        return W
      end
      if L'bEyeIsPoxed' then w('Beach','use_glassEye_doro')
      elseif not L'bDoroTalkedAboutEye' then w('Beach','use_doro',{'happened to your eye'})
      elseif not L'bGotGlassEye' then w('Dock','use_glassblowerDoor',{'glass%.%.%. eye','glass eye'}) end
    end
    -- McGee: a beard in the cat food, a monkey against the cat
    if not L'bWonMCGeeCase' and not L'bSpikedCatFood' then
      if has'beardToy' then w('Dock','use_beardToy_catFood')
      elseif not L'bBeardToyTossed' then w('Beach','use_stan',function() return L'bBeardToyTossed' and {'second thought','^Bye'} or {'magnetic beard','selling','wares'} end)
      else w('Beach','use_beardToy') end
    end
    if not L'bWonMCGeeCase' and not has'jacques' then w('Dock','use_hook_monkeyCage') w('Dock','use_monkeyCage') end
    -- Krebbs: the burned leg, violet and with both shapes
    if not L'bWonKrebbsCase' and not L'bLegLampMatches' then
      if not has'legLamp' then   -- (acid burns one shape, red; wax the other, blue)
        if has'cupAcid' then w('Dock','use_cupAcid_legLamp')
        elseif has'cupEmpty' then w('Dock','use_cupEmpty_puddleAcid')
        else w('Club','use_signShots') end
      elseif has'cupWax' then w(nil,'combine_legLamp_cupWax')
      else w('Club','use_cupEmpty_waxPuddle') w('Club','use_cupEmpty_skullCandle') end
    end
    if #W > 0 then return W end
    if not L'bGotGlassEye' or L'bEyeIsPoxed' or L'bGotMapDoro' then
      if not L'bWonMCGeeCase' then stand('McGee','Hemlock McGee','use_jacques_mcGee')
      elseif not L'bWonKrebbsCase' then stand('Krebbs','Bosun Krebbs','use_legLamp_krebbs')
      elseif not L'bWonDoroCase' then stand('Doro','Joaquin','use_mapDoro_doro') end
    else w('Court','use_grindstump',{'I object','change of venue','ex post facto'}) end
    return W
  end
  if act == 2 then
    if not has'menu' then w('Beach','use_voodooLady',{'Esponja Grande sucks'}) w('Beach','walk trigger_dialog_voodooLady',{'Esponja Grande sucks'}) return W end
    if here == 'Club' and L'bTongueNumb' and not has'pepper' and not L'bGotPepper' then
      if is'#14bf8e69ac708eb9' then w('Club','use_hook_pepper') else w('Club','use_grindstump',{'What\'s that%?','Fugu Jolokia'}) end
      return W
    end
    if L'bTongueNumb' and not L'bGotPepper' then w('Club','use_grindstump') return W end
    -- the napkin: moths for Stan's jacket
    if not L'bSpongeHasNapkin' then
      if has'coatShreds' then w(nil,'combine_sponge_coatShreds')
      elseif L'bJacketShredded' then w('Beach','use_coatShreds')
      elseif is'#11c06594254a2012' then w('Beach','use_stan',{'LeChuck doll','new souvenirs','gewgaws','souvenirs could you'})
      elseif L'bAttractingMothsWithLamp' then w('Beach','use_legLamp_stan')
      else w('J8','use_legLamp_mothsEmbers') end
      return W
    end
    -- the antipasto: the beast's paw
    if not L'bSpongeHasPaw' then
      if not has'sackSugar' and not has'sugarSack' and not L'bSpikedWell' then w('Club','use_sugarSack') end
      if has'lionPaw' then w(nil,'combine_sponge_lionPaw')
      elseif here == 'J6' then
        if L'bProppedOpenJaws' then w('J6','use_hook_lionPaw') else w('J6','use_legLamp_jungleBeast') end
      elseif L'bFireflyPathsVisible' then w('J6','use_hook_lionPaw')
      elseif L'sOnAltar' == 'Sugar Leg' then w(here == 'J11' and 'J9' or 'J11','arrive')
      elseif not L'bGotLegSack' then w('Lab','use_hook_doorOffice')
      elseif not L'bSpikedWell' then w('J10','use_sugarSack_well')
      elseif L'bSugaredLeg' and has'legDipped' then w('J11','use_legDipped_altar')
      else w('J10','use_legSack_firefliesWell') end
      return W
    end
    if L'bGotLionPaw' and here == 'J6' then w('J6','use_legLampBeastLair') end
    -- the palate cleanser: the pepper, with a numb tongue
    if not L'bSpongeHasPepper' then
      if has'pepper' then w(nil,'combine_sponge_pepper')
      elseif not L'bSawFuguJolokiaSign' then w('Club','use_pepperSign')
      else w('Lab','use_helmet') end
      return W
    end
    -- the main course: the cards in the chest behind the folded jungle
    if not L'bSpongeHasTarotCards' then
      if has'tarotCards' then w(nil,'combine_sponge_tarotCards')
      elseif here == 'J13' then w('J13','use_hook_chest')
      else
        local want = here == 'J4' and '0000' or '1111'
        BotFold = want
        local now = '' for _,k in ipairs(folds) do now = now..(L(k) and '1' or '0') end
        if now ~= want then w(nil,'fold') return W end
        w(here == 'J4' and 'J13' or 'J4','arrive')
      end
      return W
    end
    if L'bSpongeHasShock' then w(here == 'Club' and 'Club' or 'Beach', here == 'Club' and 'use_doorBeach' or 'arrive') return W end
    if here == 'Club' and not L'bStaticCharged' then w('Club','rug') return W end   -- (dessert: a shock)
    if here == 'Club' then w('Club','use_doorBeach') return W end
    w('Club','rug')
    return W
  end
  if L'bFreedHand' then w('J1','use_sponge_merFolkMachine')
  elseif not L'bHandTookSponge' then w('J1','use_sponge_merFolkMachine')
  elseif not is'#0c05ae7be3103ba8' then w('J1','use_sugarSack_bucket')
  elseif not is'#13d4c6c9ef965cbf' then w('J1','use_pepper_deSinge') w('J1','use_pepper_desinge')
  else w('J1','use_deSinge',{'wife\'s sword','past Elaine','When you\'re done with Elaine'}) w('J1','use_desinge',{'wife\'s sword'}) end
  return W
end
BotLines = {'plead not guilty','represent myself','isn\'t my fault','Esponja Grande sucks'}
local close = BotCloseUp1 or BotCloseUp
BotCloseUp1 = close
function BotCloseUp()   -- (the helmet's buttons hang on its bones, which stand right only where something is drawn: pressed directly)
  if BotPlace() ~= 'Lab' then return close() end
  for i=1,60 do Yield() if Game_GetMode() ~= eModeCloseUp then return end end
  if DialogIsRunning() then return end
  BotLog('  CLOSE-UP use_helmetButton1 (directly)')
  Game_RunSceneDialog('use_helmetButton1')
end
function BotMapWant()
  for _,x in ipairs(BotWish()) do
    local step = x.place and BotRoute('map', x.place)
    local to = step and string.gsub(step,'^map ','')
    if to then return (string.gsub(to,'^J','FlotsamJungleNight_')) end
  end
end
local examine = BotExamine1 or BotExamine
BotExamine1 = examine
function BotExamine()   -- the feast menu: its corners as the way through the jungle needs them
  if not BotFolding then return examine() end
  BotFolding = nil
  local want, fold = BotFold, {'obj_mapFoldTopLeft','obj_mapFoldTopRight','obj_mapFoldBottomLeft','obj_mapFoldBottomRight'}
  for i=1,40 do Yield() if Game_GetMode() ~= eModeExamine then return end end
  local function click(n)
    for i=1,600 do if not DialogIsRunning() then break end Yield() end
    local a = AgentFind(n)
    local ok = a and BotRealClick(a)
    BotLog('  FOLD %s%s', n, ok and '' or ' (cannot be clicked)')
    for i=1,45 do Yield() end
    for i=1,600 do if not DialogIsRunning() then break end Yield() end
  end
  for i=1,4 do
    if (L(folds[i]) and true or false) ~= (string.sub(want,i,i) == '1') then
      local half = i <= 2 and 'Top' or 'Bottom'
      if L('bMap'..half..'Folded') then click('obj_mapFold'..half) end
      click(fold[i])
    end
  end
  BotWatch()
  for i=1,3 do
    if Game_GetMode() ~= eModeExamine then return end
    BotClickAt(0.5, 0.9, 769)
    for k=1,300 do Yield() if Game_GetMode() ~= eModeExamine then return end end
  end
end
local guide = BotGuide1 or BotGuide
BotGuide1 = guide
function BotGuide(acts)   -- things that are no action of the game's: pacing the rug, folding the menu
  local x = BotWish()[1]
  if x and (x.key == 'rug' and x.place == BotPlace() or x.key == 'fold') then BotWant = x return {key=x.key} end
  if x and x.place and not string.find(x.place,'^J%d') and string.find(BotPlace(),'^J%d') and BotPlace() ~= 'J5' and AgentFind('ui_button_exitJungle') then BotWant = x return {key='leave the jungle'} end
  return guide(acts)
end
local act = BotDo1 or BotDo
BotDo1 = act
function BotDo(a)
  if a.key == 'leave the jungle' then
    BotNote(a.key) BotLog('DO leave the jungle')
    if not BotRealClick(AgentFind('ui_button_exitJungle')) then BotLog('  (no real click on it)') FlotsamJungleNight_ExitJungle() end
    for i=1,60 do Yield() end
  elseif a.key == 'fold' then
    BotNote(a.key) BotLog('DO fold %s', BotFold)
    BotFolding = true
    Inventory_Open()   -- (the game looks for the item among those shown)
    for i=1,60 do Yield() end
    Inventory_ExamineItem(kItemMenu)
    for i=1,60 do Yield() if Game_GetMode() == eModeExamine then break end end
  elseif a.key == 'rug' then
    BotNote(a.key) BotLog('DO rug')
    pcall(Inventory_ClearActiveItem)
    local r = AgentGetWorldPos(AgentFind('trigger_rug'))
    for i=1,14 do   -- (without a picture the feet have no place: each way over the rug is given as one step)
      PathAgentTo(Game_GetPlayer(), Vector(r.x + (i % 2 == 0 and 0.5 or -0.5), 0, r.z))
      for k=1,200 do Yield() if not PathAgentIsPathing(Game_GetPlayer()) or Game_GetMode() ~= eModeNavigate then break end end
      if Game_GetMode() ~= eModeNavigate or L'bStaticCharged' then break end
      Club_OnEnterRug(AgentFind('trigger_footLeft'))
    end
  else return act(a) end
end