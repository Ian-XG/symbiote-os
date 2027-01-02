import QtQuick

/* What to do, in words that are on the computer itself.
 *
 * Nothing is in here that was not read, on the day below, on the page that its
 * `src` names: health services, civil protection, the Red Cross. What could not
 * be found on such a page was left out, however well known. Where two of them
 * differ, the more careful one is given. Before changing a number, read its page.
 *
 * { id, glyph, title, lead, parts: [{ h, steps: [..], note, warn, src: [..] }] } */
QtObject {
    readonly property string read: "2 January 2027"
    readonly property var sources: ({
        "epa-water": ["US Environmental Protection Agency", "Emergency disinfection of drinking water", "https://www.epa.gov/ground-water-and-drinking-water/emergency-disinfection-drinking-water"],
        "epa-air": ["US Environmental Protection Agency", "Power outages and indoor air", "https://www.epa.gov/emergencies-iaq/power-outages-and-indoor-air-quality-iaq"],
        "r-water": ["Ready.gov", "Water", "https://www.ready.gov/water"],
        "r-food": ["Ready.gov", "Food", "https://www.ready.gov/food"],
        "r-power": ["Ready.gov", "Power outages", "https://www.ready.gov/power-outages"],
        "r-fire": ["Ready.gov", "Home fires", "https://www.ready.gov/home-fires"],
        "r-safety": ["Ready.gov", "Safety skills", "https://www.ready.gov/safety-skills"],
        "r-evac": ["Ready.gov", "Evacuation", "https://www.ready.gov/evacuation"],
        "r-quake": ["Ready.gov", "Earthquakes", "https://www.ready.gov/earthquakes"],
        "r-tsunami": ["Ready.gov", "Tsunamis", "https://www.ready.gov/tsunamis"],
        "r-flood": ["Ready.gov", "Floods", "https://www.ready.gov/floods"],
        "r-hurricane": ["Ready.gov", "Hurricanes", "https://www.ready.gov/hurricanes"],
        "r-tornado": ["Ready.gov", "Tornadoes", "https://www.ready.gov/tornadoes"],
        "r-wild": ["Ready.gov", "Wildfires", "https://www.ready.gov/wildfires"],
        "r-rad": ["Ready.gov", "Radiation emergencies", "https://www.ready.gov/radiation"],
        "r-heat": ["Ready.gov", "Extreme heat", "https://www.ready.gov/heat"],
        "r-winter": ["Ready.gov", "Winter weather", "https://www.ready.gov/winter-weather"],
        "r-kit": ["Ready.gov", "Build a kit", "https://www.ready.gov/kit"],
        "rc-cpr": ["American Red Cross", "CPR steps", "https://www.redcross.org/take-a-class/cpr/performing-cpr/cpr-steps"],
        "rc-choke": ["American Red Cross", "Choking, adult and child", "https://www.redcross.org/take-a-class/resources/learn-first-aid/adult-child-choking"],
        "rc-infant": ["American Red Cross", "Choking, infant", "https://www.redcross.org/take-a-class/resources/learn-first-aid/infant-choking"],
        "rc-bleed": ["American Red Cross", "Life-threatening bleeding", "https://www.redcross.org/take-a-class/resources/learn-first-aid/bleeding-life-threatening-external"],
        "rc-tourniquet": ["American Red Cross", "How to apply a tourniquet", "https://www.redcross.org/take-a-class/resources/articles/how-to-apply-a-tourniquet"],
        "rc-burn": ["American Red Cross", "Burns", "https://www.redcross.org/take-a-class/resources/learn-first-aid/burns"],
        "rc-bone": ["American Red Cross", "Muscle, bone and joint injuries", "https://www.redcross.org/take-a-class/resources/learn-first-aid/fractures"],
        "rc-spine": ["American Red Cross", "Head, neck and spinal injury", "https://www.redcross.org/take-a-class/resources/learn-first-aid/head-neck-spinal-injury"],
        "rc-unresponsive": ["American Red Cross", "Unresponsive and breathing", "https://www.redcross.org/take-a-class/resources/learn-first-aid/unresponsive-and-breathing-person"],
        "rc-poison": ["American Red Cross", "Poison exposure", "https://www.redcross.org/take-a-class/resources/learn-first-aid/poison-exposure"],
        "rc-eye": ["American Red Cross", "Eye injury", "https://www.redcross.org/take-a-class/resources/learn-first-aid/eye-injury"],
        "rc-diarrhea": ["American Red Cross", "Diarrhea", "https://www.redcross.org/take-a-class/resources/learn-first-aid/diarrhea"],
        "rc-frost": ["American Red Cross", "Frostbite", "https://www.redcross.org/take-a-class/resources/learn-first-aid/frostbite"],
        "rc-cold": ["American Red Cross", "Hypothermia", "https://www.redcross.org/take-a-class/resources/learn-first-aid/hypothermia"],
        "rc-heat": ["American Red Cross", "Heat stroke", "https://www.redcross.org/take-a-class/resources/learn-first-aid/heat-stroke"],
        "rc-power": ["American Red Cross", "Power outage", "https://www.redcross.org/get-help/how-to-prepare-for-emergencies/types-of-emergencies/power-outage.html"],
        "rc-generator": ["American Red Cross", "Safe generator use", "https://www.redcross.org/get-help/how-to-prepare-for-emergencies/types-of-emergencies/power-outage/safe-generator-use.html"],
        "rc-pipes": ["American Red Cross", "Frozen pipes", "https://www.redcross.org/get-help/how-to-prepare-for-emergencies/types-of-emergencies/winter-storm/frozen-pipes.html"],
        "rc-winter": ["American Red Cross", "Winter storm", "https://www.redcross.org/get-help/how-to-prepare-for-emergencies/types-of-emergencies/winter-storm.html"],
        "rc-flood": ["American Red Cross", "Flood", "https://www.redcross.org/get-help/how-to-prepare-for-emergencies/types-of-emergencies/flood.html"],
        "rc-tsunami": ["American Red Cross", "Tsunami", "https://www.redcross.org/get-help/how-to-prepare-for-emergencies/types-of-emergencies/tsunami.html"],
        "rc-fire": ["American Red Cross", "Home fire", "https://www.redcross.org/get-help/how-to-prepare-for-emergencies/types-of-emergencies/fire.html"],
        "nhs-burn": ["NHS", "Burns and scalds", "https://www.nhs.uk/conditions/burns-and-scalds/"],
        "nhs-heat": ["NHS", "Heat exhaustion and heatstroke", "https://www.nhs.uk/conditions/heat-exhaustion-heatstroke/"],
        "who-heat": ["World Health Organization", "Heat and health", "https://www.who.int/news-room/fact-sheets/detail/climate-change-heat-and-health"],
        "who-cholera": ["World Health Organization", "Cholera: questions and answers", "https://www.who.int/news-room/questions-and-answers/item/cholera-outbreaks"],
        "nws-winter": ["US National Weather Service", "Caught in a winter storm", "https://www.weather.gov/safety/winter-during"],
        "nws-flood": ["US National Weather Service", "During a flood", "https://www.weather.gov/safety/flood-during"],
        "nws-tsunami": ["US National Weather Service", "During a tsunami", "https://www.weather.gov/safety/tsunami-during"],
        "nws-radio": ["US National Weather Service", "NOAA Weather Radio", "https://www.weather.gov/nwr/"],
        "faa-signals": ["US Federal Aviation Administration", "Emergency services, ground signals", "https://www.faa.gov/air_traffic/publications/atpubs/aim_html/chap6_section_2.html"],
        "faa-distress": ["US Federal Aviation Administration", "Distress and urgency", "https://www.faa.gov/air_traffic/publications/atpubs/aim_html/chap6_section_3.html"],
        "uscg": ["US Coast Guard", "VHF channels", "https://www.navcen.uscg.gov/us-vhf-channel-information"],
        "usfs-lost": ["US Forest Service", "If you get lost", "https://www.fs.usda.gov/visit/know-before-you-go/if-you-get-lost"],
        "nps-hike": ["US National Park Service", "Hiking safety", "https://www.nps.gov/articles/hiking-safety.htm"],
        "nps-lost": ["US National Park Service", "Risks and hazards, Devils Postpile", "https://www.nps.gov/depo/planyourvisit/risks-and-hazards.htm"],
        "nps-sand": ["US National Park Service", "Hiking safety, White Sands", "https://www.nps.gov/whsa/planyourvisit/hiking-safety-tips.htm"],
        "nps-fire": ["US National Park Service", "Campfires", "https://www.nps.gov/articles/campfires.htm"],
        "lnt": ["Leave No Trace", "Dispose of waste properly", "https://lnt.org/why/7-principles/dispose-of-waste-properly/"],
        "eu": ["European Union", "112, the emergency number", "https://digital-strategy.ec.europa.eu/en/policies/112"]
    })

    readonly property var all: [
    { id: "first", glyph: "remark", title: "First steps", lead: "Get out of danger, call for help, then look after whoever needs it most.",
      parts: [
        { h: "The number to call", steps: ["911 in the United States.", "112 everywhere in the European Union, free from any phone.", "Anywhere else, find the number of your country now and write it in Notes and on paper."], src: ["rc-cpr", "eu"] },
        { h: "If you smell gas", steps: ["Open a window and get everybody out quickly.", "Turn the gas off at the main valve outside, if you can.", "Call the gas company from a neighbour's home.", "Never turn it back on yourself: that is for a professional."], src: ["r-safety"] },
        { h: "If you have to leave", steps: ["Leave early, so that bad weather does not trap you.", "Take your emergency kit.", "Unplug small appliances. Leave the fridge and freezer plugged in unless there is a risk of flooding.", "Close and lock doors and windows.", "Leave a note that says when you left and where you are going.", "Follow the recommended routes, not shortcuts: those may be blocked.", "Stay away from fallen power lines."], src: ["r-evac"] },
        { h: "Telling your family", steps: ["Send messages instead of calling. Networks are often down or busy after a disaster, and calls should be kept for emergencies."], src: ["r-tsunami", "r-quake"] }] },

    { id: "blackout", glyph: "power", title: "Power cut", lead: "Keep the cold in the fridge, keep fumes outside, and save the batteries.",
      parts: [
        { h: "Right away", steps: ["Use torches, not candles.", "Unplug appliances and electronics: the power can come back with a surge that damages them.", "Keep the fridge and the freezer closed.", "Turn on Blackout mode on this computer."], src: ["rc-power", "r-power"] },
        { h: "Food in the fridge", steps: ["A closed fridge keeps food cold for about 4 hours.", "A full freezer keeps its temperature for about 48 hours, a half full one for about 24.", "Eat fresh food that spoils first.", "Throw away meat, fish, eggs and leftovers that have been above 4 °C for 2 hours or more.", "When in doubt, throw it out."], src: ["r-power", "r-food", "rc-power"] },
        { h: "With a generator", steps: ["Only outdoors, at least 6 metres (20 feet) from windows, doors and attached garages.", "Keep it dry, and do not touch it with wet hands.", "Plug appliances straight into it, or use a heavy-duty outdoor extension cord.", "Never plug it into a wall socket: that can electrocute line workers and neighbours.", "Turn it off and let it cool before you refuel."],
          warn: "Carbon monoxide has no colour and no smell, and it kills. Opening windows or using fans does not prevent it. If you feel sick, dizzy or weak, get to fresh air at once and call for help.", src: ["r-power", "rc-generator"] },
        { h: "Heating and cooking", steps: ["Never heat the house with a gas stove or an oven.", "Camp stoves, barbecues and charcoal only outdoors.", "Never run a car inside a garage, not even with the door open.", "If your home is too hot or too cold, go somewhere with power."], src: ["r-power", "r-food", "epa-air", "rc-power"] },
        { h: "Medicine and medical devices", steps: ["Ask your doctor or pharmacist beforehand how long your medicine keeps without a fridge, and what to do about devices that need power.", "If the power is out for more than a day, throw away medicine that should be refrigerated, unless its label says otherwise, and get a new supply."], src: ["r-power"] },
        { h: "Fallen power lines", steps: ["Stay at least 10 metres (35 feet) away from them and from anything they touch.", "Call the emergency number."], src: ["rc-power"] }] },

    { id: "water", glyph: "water", title: "Water", lead: "At least 4 litres (one gallon) a day for each person, to drink and to wash. In very hot weather the need can double.",
      parts: [
        { h: "Boil it: the safest way", steps: ["If it is cloudy, let it settle and filter it through a clean cloth, a paper towel or a coffee filter.", "Bring it to a rolling boil for at least 1 minute. Above 1,000 metres, 3 minutes.", "Let it cool by itself, and keep it in clean containers with covers."], src: ["epa-water", "r-water"] },
        { h: "Or disinfect it with household bleach", steps: ["Only regular, unscented bleach with 6 or 8.25 % sodium hypochlorite. Not scented, not color-safe, not with added cleaners. Less than a year old.", "Filter cloudy water first, as above.", "With a clean dropper: 2 drops for each litre. For each gallon, 8 drops of 6 % bleach or 6 drops of 8.25 %.", "Double it if the water is cloudy, coloured or very cold.", "Stir, and let it stand for 30 minutes.", "It should smell slightly of chlorine. If not, repeat the dose and wait 15 minutes more. If it still does not, find other water."], src: ["epa-water", "r-water"] },
        { h: "What this does not remove", steps: ["Heavy metals, salts and most other chemicals stay in the water, boiled or disinfected.", "Do not use water that has things floating in it, a dark colour or a strange smell."], src: ["epa-water"] },
        { h: "Where to find it", steps: ["Melted ice cubes.", "The hot water tank and the pipes of the house.", "Rivers and lakes. Flowing water is generally better than still water.", "Treat all of it first."], src: ["epa-water"] },
        { h: "Do not ration it", steps: ["Drink what you need today, and look for more for tomorrow.", "Lower your need instead: move less and stay cool.", "Children, nursing mothers and sick people may need more.", "Alcohol and drinks with caffeine do not take the place of water."], src: ["r-water"] },
        { h: "Storing it", steps: ["Bottled water in its sealed container, in a cool dark place.", "In your own containers, food-grade and clean, replaced every six months."], src: ["r-water"] }] },

    { id: "aid", glyph: "shield", title: "First aid", lead: "Call the emergency number first if you can. This helps until help arrives, and does not replace a first aid course or a doctor.",
      parts: [
        { h: "No response and no breathing", steps: ["Shout, tap the shoulder, shout again. Take no more than 10 seconds.", "No response, and not breathing or only gasping: call for help and send for a defibrillator.", "On their back on a firm, flat surface. Both hands on the centre of the chest, shoulders over your hands, elbows locked.", "Push at least 5 cm (2 inches) deep, 100 to 120 times a minute, and let the chest come back up after each push.", "After every 30 pushes give 2 breaths of about 1 second, if you are trained. Otherwise keep pushing.", "Use the defibrillator as soon as it is there."], note: "Tools has a beat of 110 a minute to push to.", src: ["rc-cpr", "rc-unresponsive", "rc-poison"] },
        { h: "Severe bleeding", steps: ["Press firmly and steadily on the wound with a dressing or a clean cloth, and do not stop.", "If blood soaks through, put another one on top and leave the first in place.", "Do not pull out an object that is stuck in the wound. Press around it.", "On an arm or a leg, if it threatens life and you have a tourniquet, use it: see below.", "Keep the person from getting cold."], src: ["rc-bleed"] },
        { h: "A tourniquet", steps: ["Place it 5 to 8 cm (2 to 3 inches) above the wound, between the wound and the heart. Not on the wound and not on a joint.", "Pull the strap as tight as you can, then twist the rod until the bleeding stops, and secure it. It will hurt.", "Write down the time and tell the emergency team.", "If it still bleeds, put a second one above the first."], warn: "Do not loosen it or take it off. Only a medical professional should.", src: ["rc-tourniquet"] },
        { h: "Choking, adult or child", steps: ["If they can cough, speak or cry, encourage them to keep coughing and stay with them.", "If not, call for help. Bend them forward and give 5 firm blows between the shoulder blades with the heel of your hand.", "Then 5 abdominal thrusts: from behind, a fist just above the navel, your other hand over it, pull inward and upward.", "Repeat 5 and 5 until they can cough, speak or cry.", "If they are pregnant or too large to reach around, push on the chest instead.", "If they stop responding, lower them to the floor and start CPR."], src: ["rc-choke"] },
        { h: "Choking, baby under one year", steps: ["Face down along your forearm, on your thigh, head lower than the body.", "5 firm blows between the shoulder blades with the heel of your hand.", "Turn the baby face up, head still lower, and give 5 quick chest thrusts about 4 cm (1½ inches) deep.", "Repeat 5 and 5 until the baby coughs or cries.", "If the baby stops responding, start CPR.", "Never put a finger in the mouth unless you can see the object."], src: ["rc-infant"] },
        { h: "Burns", steps: ["Cool running water for 20 minutes, as soon as possible. Without running water, a cool wet cloth.", "No ice, no butter, no creams.", "Take off clothes and jewellery near the burn, but not what is stuck to it.", "When it has cooled, lay cling film or a clean dressing over it loosely.", "With a large burn, watch that the person does not get too cold, above all a child."],
          warn: "Get medical help for burns on the face, hands, feet, joints or genitals, for large or deep ones, for those from electricity or chemicals, and for small children and old people.", src: ["nhs-burn", "rc-burn"] },
        { h: "A possible broken bone", steps: ["Treat every bad injury to a muscle, bone or joint as if it were broken.", "Let them rest without moving or straightening it.", "If the skin is closed, a cold pack in a thin towel for up to 20 minutes.", "If it bleeds, press on it as above.", "Call for help if it is bent, if they cannot move it, or if it is cold, numb or tingling below."], src: ["rc-bone"] },
        { h: "Head, neck or back", steps: ["Tell them not to move.", "Leave them as you found them, unless you have to give CPR, stop severe bleeding or get them out of danger.", "Leave a helmet on, unless you have to give CPR."], src: ["rc-spine", "rc-unresponsive"] },
        { h: "No response, but breathing", steps: ["Call for help.", "Lay them on their side, in the recovery position, unless the head, neck or back may be hurt.", "Keep them from getting cold or overheated, and keep checking that they breathe."], src: ["rc-unresponsive"] },
        { h: "Diarrhoea and dehydration", steps: ["Replace what is lost: oral rehydration solution, in small and frequent amounts.", "With no packets of it, mix 1 litre of safe water, 6 teaspoons of sugar and half a teaspoon of salt.", "Without any of that, keep them drinking whatever there is."],
          warn: "Get medical help if there is blood, if they cannot keep fluids down, if a child has not urinated for more than 6 hours or a baby for 3, or if they are confused or unusually sleepy.", src: ["who-cholera", "rc-diarrhea"] },
        { h: "Poison", steps: ["Call the poison centre or the emergency number. Say what it was, how much, and when.", "Give nothing to eat or drink unless they tell you to.", "Chemicals in the eye: rinse with water until help arrives, with that eye lower than the other.", "Chemicals on the skin: brush off powder with gloves or a cloth, rinse off liquid with water."], src: ["rc-poison", "rc-eye", "rc-burn"] }] },

    { id: "cold", glyph: "moon", title: "Cold", lead: "Stay dry, stay covered, and never burn anything indoors to keep warm unless it is made for that.",
      parts: [
        { h: "At home with no heating", steps: ["Close off the rooms you do not need.", "Put towels or rags in the cracks under doors, and close blinds and curtains.", "Wear layers of loose, warm clothes, and take some off before you sweat.", "Eat, and drink plenty, without caffeine or alcohol.", "Let the cold tap drip so that the pipes do not freeze."], warn: "Never heat with a gas stove, an oven or a barbecue.", src: ["nws-winter", "rc-pipes", "r-winter"] },
        { h: "Too cold: hypothermia", steps: ["Shivering, confusion, fumbling hands, slurred speech, drowsiness. When shivering stops, it is getting worse.", "Call for help.", "Move them somewhere warm, take off wet clothes, and cover them with dry blankets, head and neck too.", "Warm the centre of the body first: chest, neck, head and groin. Slowly.", "Warm water bottles wrapped in cloth help, if a doctor is far away.", "If they are alert and can swallow, small sips of something warm without caffeine."], src: ["r-winter", "rc-cold", "rc-winter"] },
        { h: "Frostbite", steps: ["Numb, white or greyish yellow skin, firm or waxy.", "Go somewhere warm. Take off wet clothes and jewellery.", "Put it in lukewarm water, 37 to 40 °C: it should feel warm, not hot.", "With no water, warm it against warm skin.", "Never rub it, do not use a heating pad and do not break blisters.", "Do not let it freeze again."], src: ["r-winter", "rc-frost"] },
        { h: "Stuck in a car in the snow", steps: ["Stay with the car. In wind and snow one gets lost quickly.", "Run the engine about 10 minutes each hour, with a window open a little.", "Keep the exhaust pipe clear of snow.", "Turn on the inside light when the engine runs, and tie a bright cloth to the car."], src: ["nws-winter", "rc-winter"] },
        { h: "Outside with no shelter", steps: ["Stay dry and cover all your skin.", "Make a windbreak, a lean-to or a snow cave.", "Melt snow before you drink it. Eating it cools the body.", "Move arms, legs, fingers and toes now and then, without sweating."], src: ["nws-winter"] }] },

    { id: "heat", glyph: "sun", title: "Heat", lead: "Keep out of the sun, drink, and wet your skin. Look in on anybody who lives alone.",
      parts: [
        { h: "Keep cool", steps: ["Close windows and curtains while it is hotter outside than inside. Open the windows after dark, when it is cooler out.", "Spend 2 to 3 hours of the day somewhere cool.", "Wet your skin with a damp cloth or a spray, or wear light wet clothes.", "Drink a cup of water an hour, 2 to 3 litres a day at least.", "Do not count on a fan alone. Above 40 °C it heats the body.", "Never leave children or animals in a parked vehicle, for any time at all."], src: ["who-heat", "nhs-heat", "r-heat"] },
        { h: "Heat exhaustion", steps: ["Tired, dizzy, headache, sick, cramps, heavy sweating, pale and clammy skin.", "Move them somewhere cool and take off unnecessary clothes.", "Give them plenty of water, or a sports or rehydration drink.", "Cool the skin with water and fan them. Cold packs wrapped in cloth, at the armpits and the neck.", "They should feel better within 30 minutes. If not, call for help: it may be heatstroke."], src: ["nhs-heat"] },
        { h: "Heatstroke", steps: ["Very hot, confused, lack of coordination, fast breathing, a seizure or unconscious. The skin may be dry.", "Call the emergency number. It is an emergency.", "Cool them at once. Best is cold water up to the neck for 15 minutes, or until they are no longer confused.", "If that is not possible: ice packs or cold wet cloths on head, neck, armpits and groin, a cold shower, or wet them and fan them.", "Keep cooling until they improve or help arrives."], src: ["rc-heat", "nhs-heat", "r-heat"] }] },

    { id: "food", glyph: "food", title: "Food", lead: "Keep several days of food that needs no fridge, no cooking and no water. Two weeks is better.",
      parts: [
        { h: "What to keep", steps: ["Food your family will eat, and think of special diets.", "Canned meat, fruit and vegetables that are ready to eat, and a manual can opener.", "Ready-to-feed formula, if there is a baby."], src: ["r-food", "rc-power"] },
        { h: "What to throw away", steps: ["Cans that are swollen, dented or corroded, even if the food looks good.", "Anything that looks or smells strange, even if the can looks normal.", "Anything that touched flood water.", "Food that should be cold and has been at room temperature for 2 hours or more."], src: ["r-food"] },
        { h: "Frozen food that thawed", steps: ["It can be frozen again if it still has ice crystals.", "It can usually be eaten if it is still as cold as in the fridge."], src: ["r-food"] },
        { h: "Cooking without power", steps: ["Charcoal grills and camp stoves only outdoors.", "Canned food can be eaten cold, straight from the can.", "To heat it in the can: wash and disinfect the can, take off the label, and open it first."], src: ["r-food"] }] },

    { id: "signals", glyph: "flag", title: "Lost, or calling for help", lead: "Stop, stay calm and stay where you are. Somebody who stays is easier to find.",
      parts: [
        { h: "Lost", steps: ["Stop. Stay calm. Stay where you are.", "Think: how did you get here, and what should you be able to see?", "Look around, and use a compass if you have one. If you are on a trail, stay on it.", "Plan, and move only if you are very sure of the way. At night, hurt or exhausted, stay.", "Following a stream downhill is the very last resort: it is often a difficult path."], src: ["usfs-lost", "nps-sand"] },
        { h: "Being heard and seen", steps: ["Shout, whistle, stop and listen.", "Flash sunlight at rescuers with a mirror or a piece of aluminium foil.", "Call, and say where you are and where you started in as much detail as you can. If a call does not go through, try a message.", "Searching for signal drains a phone quickly. Turn it off or use aeroplane mode in between."], src: ["nps-lost", "nps-sand", "nps-hike"] },
        { h: "Signs on the ground, for aircraft", steps: ["V: we need assistance", "X: we need medical assistance", "N: no", "Y: yes", "An arrow: we are going this way", "If in doubt, SOS."], note: "At least 3 metres (10 feet) high, of cloth, wood, stones or trodden snow, in a colour that stands out from the ground. The pilot answers by rocking the wings.", src: ["faa-signals"] },
        { h: "Before you go", steps: ["Leave a plan with somebody who is not coming: where, with whom, and when you will be back.", "Take a map, water, food, extra clothes, a torch, a whistle and a first aid kit."], src: ["nps-hike", "nps-sand"] },
        { h: "A toilet in the wild", steps: ["A hole 15 to 20 cm (6 to 8 inches) deep, at least 60 metres (200 feet) from water, camp and trails. Cover it afterwards."], src: ["lnt"] }] },

    { id: "radio", glyph: "network", title: "Radio", lead: "A radio with batteries or a hand crank brings news when phones and the internet are down.",
      parts: [
        { h: "Weather and warnings", steps: ["In the United States and its territories, NOAA Weather Radio, day and night. It needs a receiver made for it.", "162.400, 162.425, 162.450, 162.475, 162.500, 162.525 and 162.550 MHz."], src: ["nws-radio"] },
        { h: "Distress", steps: ["At sea: VHF channel 16, 156.800 MHz. Only for distress, safety and calling.", "In the air: 121.500 MHz.", "MAYDAY three times for danger to life, PAN-PAN three times for what is urgent. Then who you are, where you are, and what is wrong."], warn: "A false distress call is a crime.", src: ["uscg", "faa-distress"] },
        { h: "With this computer", steps: ["A radio receiver on USB, of the kind called RTL-SDR, can listen to these. It cannot transmit.", "With one plugged in, in the terminal:  rtl_fm -M fm -f 162.55M -s 24k | aplay -r 24k -f S16_LE", "Tools has the alphabet to spell names over the radio."], src: [] }] },

    { id: "nature", glyph: "pulse", title: "Earthquake, flood, storm", lead: "What to do while it happens, and right after.",
      parts: [
        { h: "Earthquake", steps: ["Drop onto your hands and knees.", "Cover your head and neck. Get under a sturdy table if there is one near, or next to an inner wall, away from windows.", "Hold on until it stops. Do not run outside.", "In bed: stay, face down, a pillow over head and neck.", "Outside: go to an open place away from buildings, trees and power lines.", "In a car: pull over and stop."], src: ["r-quake"] },
        { h: "After the earthquake", steps: ["Expect more shocks.", "Leave a damaged building and move away from it.", "Trapped: send a message, or bang on a pipe or a wall. Use a whistle instead of shouting, and cover your mouth with your shirt.", "Near the sea: go inland or to high ground as soon as the shaking stops."], src: ["r-quake"] },
        { h: "Tsunami", steps: ["Signs: an earthquake near the coast, a loud roar from the sea, or water that suddenly rises or drains away.", "Go at once. Do not wait for a warning.", "At least 30 metres (100 feet) above the sea, or as far inland as you can, 1.6 km (1 mile) at least.", "The first wave may not be the last or the largest. It can go on for hours or days.", "Go back only when the authorities say so."], src: ["r-tsunami", "rc-tsunami", "nws-tsunami"] },
        { h: "Flood", steps: ["Go to higher ground, or to a higher floor.", "Do not walk, swim or drive through it. 15 cm (6 inches) of moving water can knock you down, 30 cm (12 inches) can carry a car away.", "Not into a closed attic: the water can trap you there.", "Stay off bridges over fast water.", "Do not go into a room where the water covers sockets or cables."], src: ["r-flood", "rc-flood", "nws-flood"] },
        { h: "Hurricane", steps: ["Leave if you are told to.", "Against the wind: a storm shelter or an inner room.", "If water traps you: the highest floor, not a closed attic."], src: ["r-hurricane"] },
        { h: "Tornado", steps: ["A small inner room with no windows, or a cellar, on the lowest floor of a solid building.", "Cover head and neck with your arms, and put furniture or blankets around you.", "Not under a bridge."], src: ["r-tornado"] },
        { h: "Wildfire", steps: ["Leave at once if you are told to.", "Trapped: call and say where you are, and turn on the lights so that you can be found.", "Against smoke: an N95 mask, or a closed room with the windows and doors shut."], src: ["r-wild"] },
        { h: "Radiation", steps: ["Get inside. Stay inside. Stay tuned.", "The middle or the cellar of a large building of brick or concrete, away from windows.", "Turn off fans and ventilation. Close windows and doors.", "Stay for the first 24 hours, unless there is danger inside or the authorities say otherwise. Radiation falls quickly in that time.", "Were you outside: take off the outer clothes carefully, and wash with soap and water."], src: ["r-rad"] }] },

    { id: "fire", glyph: "flame", title: "Fire", lead: "A fire can threaten life in two minutes. Get out, stay out, call for help.",
      parts: [
        { h: "The house is on fire", steps: ["Get down and crawl low, under the smoke, to the way out.", "Feel a door and its handle before you open it. If it is hot, or smoke comes round it, leave it closed and use another way.", "Open doors slowly, ready to shut them.", "Once out, stay out. Never go back for anything or anyone: tell the firefighters."], src: ["r-fire", "rc-fire"] },
        { h: "If you cannot get out", steps: ["Close the door. Cover vents and the cracks round it with cloth or tape.", "Call and say where you are.", "Signal at the window with a light cloth or a torch."], src: ["r-fire"] },
        { h: "Clothes on fire", steps: ["Stop, drop to the ground, cover your face, and roll until it is out.", "If they cannot roll, smother the flames with a blanket or a towel.", "Then cool the burn: see First aid."], src: ["r-fire"] },
        { h: "Carbon monoxide", steps: ["It has no colour and no smell. It comes from generators, grills, camp stoves, gas ovens and engines.", "Feeling sick, dizzy or weak near one of them: get to fresh air, and call from there.", "Keep an alarm with a battery on every floor."], src: ["rc-generator", "r-power", "epa-air"] },
        { h: "A campfire", steps: ["Tent, gear and anything that burns at least 4.5 metres (15 feet) away.", "Keep it small, never leave it alone, and keep water beside it.", "To put it out: plenty of water over fire and coals. With no water, stir sand or earth into the coals until they are out.", "If it is too hot to touch, do not leave."], src: ["nps-fire"] },
        { h: "Before it happens", steps: ["Smoke alarms on every floor, tested every month.", "Two ways out of every room, practised twice a year.", "An extinguisher that you have learnt to use."], src: ["rc-fire", "r-fire", "r-safety"] }] },

    { id: "computer", glyph: "display", title: "This computer, offline", lead: "What it can do with no network and little power.",
      parts: [
        { h: "While there is a connection", steps: ["Maps: download where you live and where you would go.", "Library: a book of medicine first.", "Models: a small language model, if there is memory for it. It can be wrong: never follow it on health or safety without checking.", "Backup: a copy of your files on another disk."], src: [] },
        { h: "To make the battery last", steps: ["Turn on Blackout mode.", "Turn off Wi-Fi when there is none, and unplug what you do not use.", "Put the computer to sleep between uses."], src: [] },
        { h: "To share", steps: ["Drop sends files to computers near you on the same Wi-Fi, with no internet."], src: [] }] }
    ]

    /** For Kit: [{ t, l: [[id, words]] }] */
    readonly property var kitFrom: ["r-kit", "r-food", "rc-power"]
    readonly property var kit: [
        { t: "Water and food", l: [["water", "Water, 4 litres a day for each person, for several days"], ["food", "Food that keeps, for several days"], ["opener", "A manual can opener"], ["baby", "Formula, bottles and nappies, if there is a baby"], ["pet", "Food and extra water for pets"]] },
        { t: "Light, power and news", l: [["torch", "A torch for each person"], ["batteries", "Extra batteries"], ["radio", "A radio with batteries or a hand crank"], ["bank", "A phone, its charger and a power bank"]] },
        { t: "Health", l: [["aid", "A first aid kit"], ["medicine", "Your medicines, and the prescriptions"], ["glasses", "Spare glasses or contact lenses"], ["soap", "Soap, hand sanitizer and wipes"], ["bags", "Moist towelettes, rubbish bags and ties"]] },
        { t: "Clothes and shelter", l: [["blanket", "A sleeping bag or a warm blanket for each person"], ["clothes", "A complete change of clothes and sturdy shoes"], ["sheet", "Plastic sheeting, scissors and duct tape"], ["lighter", "Matches in a waterproof container"]] },
        { t: "Tools", l: [["whistle", "A whistle"], ["mask", "Dust masks"], ["wrench", "A wrench or pliers, to turn off gas and water"], ["extinguisher", "A fire extinguisher"], ["alarm", "Smoke and carbon monoxide alarms with batteries"]] },
        { t: "Papers", l: [["ids", "Copies of important documents, in something waterproof"], ["cash", "Cash"], ["numbers", "Phone numbers, and where to meet, on paper"], ["paper", "Maps of the area, on paper"]] },
        { t: "On this computer", l: [["maps", "Maps of the region"], ["books", "A book of medicine"], ["copy", "A copy of your files"]] }
    ]
}
