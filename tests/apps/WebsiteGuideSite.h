// A whole website as the guide of the editor makes it of its questions (first-site.js), for a shop with everything typed: its pages,
// those for the law, and what all of them share. website-first.test.mjs holds it in step; the server is asked to take and draw it
// (WebsiteContentTests.cpp).
#pragma once

namespace WebsiteTests
{
	inline constexpr const char* GuidePages = R"json([{"sections":[
{"id":"g1","name":"Opening","background":"art:counter","items":[
{"id":"g2","type":"title","col":1,"span":7,"row":1,"rows":3,"text":[{"t":"Good things, chosen with care"}],"size":"big"},
{"id":"g3","type":"words","col":1,"span":6,"row":4,"rows":1,"text":[{"t":"We keep what is good."}]},
{"id":"g4","type":"button","col":1,"span":3,"row":5,"rows":1,"label":"Come and visit","to":"/site/contact","style":"full"},
{"id":"g5","type":"button","col":4,"span":3,"row":5,"rows":1,"label":"See more","to":"/site/own","style":"line"}],"room":"large"},
{"id":"g6","name":"What you find here","background":"ground","items":[
{"id":"g7","type":"title","col":1,"span":12,"row":1,"rows":1,"text":[{"t":"What you find here"}]},
{"id":"g8","type":"card","col":1,"span":4,"row":2,"rows":4,"title":"[What you sell most]","text":[{"t":"Say in a sentence what makes it good."}],"art":"","icon":"basket"},
{"id":"g9","type":"card","col":5,"span":4,"row":2,"rows":4,"title":"New in the shop","text":[{"t":"[What is new at the moment]"}],"art":"","icon":"star"},
{"id":"g10","type":"card","col":9,"span":4,"row":2,"rows":4,"title":"Presents","text":[{"t":"Something for every occasion, and wrapped if you like."}],"art":"","icon":"gift"}]},
{"id":"g11","name":"How it goes","background":"soft","items":[
{"id":"g12","type":"title","col":1,"span":12,"row":1,"rows":1,"text":[{"t":"How it goes"}]},
{"id":"g13","type":"card","col":1,"span":4,"row":2,"rows":4,"title":"Look around","text":[{"t":"Here, or in the shop."}],"art":"","mark":"1"},
{"id":"g14","type":"card","col":5,"span":4,"row":2,"rows":4,"title":"Ask us","text":[{"t":"We help you find the right thing."}],"art":"","mark":"2"},
{"id":"g15","type":"card","col":9,"span":4,"row":2,"rows":4,"title":"Take it home","text":[{"t":"Or tell us where it should go."}],"art":"","mark":"3"}]},
{"id":"g16","name":"Call to action","background":"spark","items":[
{"id":"g17","type":"title","col":1,"span":8,"row":1,"rows":1,"text":[{"t":"Shall we talk?"}]},
{"id":"g18","type":"button","col":10,"span":3,"row":1,"rows":1,"label":"Come and visit","to":"/site/contact","style":"full"}],"room":"small"}]},{"sections":[
{"id":"g19","name":"A page title","background":"soft","items":[
{"id":"g20","type":"title","col":1,"span":8,"row":1,"rows":1,"text":[{"t":"Products"}],"size":"big"},
{"id":"g21","type":"words","col":1,"span":8,"row":2,"rows":1,"text":[{"t":"Some of what there is. Ask us for the rest."}]}],"room":"small"},
{"id":"g22","name":"Some of what we have","background":"ground","items":[
{"id":"g23","type":"title","col":1,"span":4,"row":1,"rows":2,"text":[{"t":"Some of what we have"}]},
{"id":"g24","type":"pairs","col":5,"span":8,"row":1,"rows":5,"list":[{"title":"[Product]","value":"[Price]"},{"title":"[Product]","value":"[Price]"},{"title":"[Product]","value":"[Price]"},{"title":"[Product]","value":"[Price]"}]}]},
{"id":"g25","name":"Call to action","background":"spark","items":[
{"id":"g26","type":"title","col":1,"span":8,"row":1,"rows":1,"text":[{"t":"Shall we talk?"}]},
{"id":"g27","type":"button","col":10,"span":3,"row":1,"rows":1,"label":"Come and visit","to":"/site/contact","style":"full"}],"room":"small"}]},{"sections":[
{"id":"g28","name":"A page title","background":"soft","items":[
{"id":"g29","type":"title","col":1,"span":8,"row":1,"rows":1,"text":[{"t":"About us"}],"size":"big"},
{"id":"g30","type":"words","col":1,"span":8,"row":2,"rows":1,"text":[{"t":"Who we are, and how we work."}]}],"room":"small"},
{"id":"g31","name":"Our story","background":"ground","items":[
{"id":"g32","type":"picture","col":1,"span":6,"row":1,"rows":8,"art":"counter","alt":"Shelves and a counter in a shop"},
{"id":"g33","type":"title","col":8,"span":5,"row":2,"rows":1,"text":[{"t":"How it began"}]},
{"id":"g34","type":"words","col":8,"span":5,"row":3,"rows":4,"text":[{"t":"[When and how it began]\n[Who works here]"}]}]}]},{"sections":[
{"id":"g35","name":"A page title","background":"soft","items":[
{"id":"g36","type":"title","col":1,"span":8,"row":1,"rows":1,"text":[{"t":"Questions"}],"size":"big"},
{"id":"g37","type":"words","col":1,"span":8,"row":2,"rows":1,"text":[{"t":"What people ask us most."}]}],"room":"small"},
{"id":"g38","name":"Questions","background":"ground","items":[
{"id":"g39","type":"questions","col":3,"span":8,"row":1,"rows":5,"list":[{"title":"Can I bring something back?","text":"[How long, and how]"},{"title":"Do you order things for me?","text":"Ask us. We see what is possible."},{"title":"How can I pay?","text":"[Ways to pay]"}]}]}]},{"sections":[
{"id":"g40","name":"A page title","background":"soft","items":[
{"id":"g41","type":"title","col":1,"span":8,"row":1,"rows":1,"text":[{"t":"Contact"}],"size":"big"},
{"id":"g42","type":"words","col":1,"span":8,"row":2,"rows":1,"text":[{"t":"Call us at "},{"t":"+49 30 1234","to":"tel:+49301234"},{"t":"."},{"t":" "},{"t":"Write to "},{"t":"hello@example.com","to":"mailto:hello@example.com"},{"t":"."}]}],"room":"small"},
{"id":"g43","name":"Write to us","background":"ground","items":[
{"id":"g44","type":"title","col":1,"span":5,"row":1,"rows":1,"text":[{"t":"How can we help?"}]},
{"id":"g45","type":"words","col":1,"span":5,"row":2,"rows":2,"text":[{"t":"Tell us what you need. We write back to you."}]},
{"id":"g46","type":"form","col":7,"span":6,"row":1,"rows":9,"name":"Contact","label":"Send","thanks":"Thank you. We will write to you soon.","list":[{"title":"Your name","kind":"name","needed":true},{"title":"Your e-mail address","kind":"email","needed":true},{"title":"How can we help?","kind":"long","needed":true}]}]},
{"id":"g47","name":"Where and when","background":"soft","items":[
{"id":"g48","type":"map","col":1,"span":7,"row":1,"rows":7,"place":"Mill Lane 4, 12345 Milltown"},
{"id":"g49","type":"pairs","col":8,"span":5,"row":1,"rows":5,"list":[{"title":"Monday to Friday","value":"9 – 18"},{"title":"Saturdays by arrangement","value":""}],"heading":"Open"}]}]}])json";
	inline constexpr const char* GuideLegalPages = R"json([{"sections":[
{"id":"g50","name":"Privacy","background":"ground","items":[
{"id":"g51","type":"title","col":1,"span":8,"row":1,"rows":1,"text":[{"t":"Privacy"}],"size":"big"},
{"id":"g52","type":"title","col":1,"span":8,"row":2,"rows":1,"text":[{"t":"Who is responsible"}],"size":"small"},
{"id":"g53","type":"words","col":1,"span":8,"row":3,"rows":4,"text":[{"t":"Miller\nMill Lane 4\n12345 Milltown\n"},{"t":"hello@example.com","to":"mailto:hello@example.com"},{"t":"\n"},{"t":"+49 30 1234","to":"tel:+49301234"}]},
{"id":"g54","type":"title","col":1,"span":8,"row":7,"rows":1,"text":[{"t":"When you look at these pages"}],"size":"small"},
{"id":"g55","type":"words","col":1,"span":8,"row":8,"rows":2,"text":[{"t":"To send you a page, our server has to know the address of your device on the internet. [What is noted of a visit, and when it is deleted]"}]},
{"id":"g56","type":"title","col":1,"span":8,"row":10,"rows":1,"text":[{"t":"What stays in your browser"}],"size":"small"},
{"id":"g57","type":"words","col":1,"span":8,"row":11,"rows":3,"text":[{"t":"These pages set no cookies. When you close a notice or a window, or choose a language, your browser remembers that on your device, so that you are not asked again. We are not told. You can delete it in your browser at any time."}]},
{"id":"g58","type":"title","col":1,"span":8,"row":14,"rows":1,"text":[{"t":"When you write to us"}],"size":"small"},
{"id":"g59","type":"words","col":1,"span":8,"row":15,"rows":4,"text":[{"t":"What you fill in to a form is sent to us and kept, together with the page you sent it from, so that we can answer you. [How long messages are kept] For two days we also keep a code made from the address of your device, so that nobody can send us a flood of messages."}]},
{"id":"g60","type":"title","col":1,"span":8,"row":19,"rows":1,"text":[{"t":"Films, maps and sharing"}],"size":"small"},
{"id":"g61","type":"words","col":1,"span":8,"row":20,"rows":3,"text":[{"t":"A film or a map opens at the company that shows it, in a new tab, and only when you click it. So does a button that shares a page with others. That company then knows of your visit."}]},
{"id":"g62","type":"title","col":1,"span":8,"row":23,"rows":1,"text":[{"t":"Your rights"}],"size":"small"},
{"id":"g63","type":"words","col":1,"span":8,"row":24,"rows":3,"text":[{"t":"You may ask what we keep about you, and have it corrected or deleted. Write to us: "},{"t":"hello@example.com","to":"mailto:hello@example.com"},{"t":". You may also turn to the authority for data protection: [Name of the authority]"}]},
{"id":"g64","type":"words","col":1,"span":8,"row":27,"rows":2,"text":[{"t":"Written on [Date]"}]}]}]},{"sections":[
{"id":"g65","name":"Imprint","background":"ground","items":[
{"id":"g66","type":"title","col":1,"span":8,"row":1,"rows":1,"text":[{"t":"Imprint"}],"size":"big"},
{"id":"g67","type":"words","col":1,"span":8,"row":2,"rows":4,"text":[{"t":"Miller\n[Kind of company]\nMill Lane 4\n12345 Milltown"}]},
{"id":"g68","type":"title","col":1,"span":8,"row":6,"rows":1,"text":[{"t":"Represented by"}],"size":"small"},
{"id":"g69","type":"words","col":1,"span":8,"row":7,"rows":2,"text":[{"t":"[Name]"}]},
{"id":"g70","type":"title","col":1,"span":8,"row":9,"rows":1,"text":[{"t":"Contact"}],"size":"small"},
{"id":"g71","type":"words","col":1,"span":8,"row":10,"rows":2,"text":[{"t":"+49 30 1234","to":"tel:+49301234"},{"t":"\n"},{"t":"hello@example.com","to":"mailto:hello@example.com"}]},
{"id":"g72","type":"title","col":1,"span":8,"row":12,"rows":1,"text":[{"t":"Register"}],"size":"small"},
{"id":"g73","type":"words","col":1,"span":8,"row":13,"rows":2,"text":[{"t":"[Court and number]"}]},
{"id":"g74","type":"title","col":1,"span":8,"row":15,"rows":1,"text":[{"t":"Tax number"}],"size":"small"},
{"id":"g75","type":"words","col":1,"span":8,"row":16,"rows":2,"text":[{"t":"[VAT number]"}]},
{"id":"g76","type":"title","col":1,"span":8,"row":18,"rows":1,"text":[{"t":"Responsible for what stands here"}],"size":"small"},
{"id":"g77","type":"words","col":1,"span":8,"row":19,"rows":2,"text":[{"t":"[Name and address]"}]},
{"id":"g78","type":"title","col":1,"span":8,"row":21,"rows":1,"text":[{"t":"Watched over by"}],"size":"small"},
{"id":"g79","type":"words","col":1,"span":8,"row":22,"rows":2,"text":[{"t":"[Name of the authority]"}]}]}]},{"sections":[
{"id":"g80","name":"Terms","background":"ground","items":[
{"id":"g81","type":"title","col":1,"span":8,"row":1,"rows":1,"text":[{"t":"Terms"}],"size":"big"},
{"id":"g82","type":"title","col":1,"span":8,"row":2,"rows":1,"text":[{"t":"What these terms are for"}],"size":"small"},
{"id":"g83","type":"words","col":1,"span":8,"row":3,"rows":2,"text":[{"t":"They are for everything you order from Miller."}]},
{"id":"g84","type":"title","col":1,"span":8,"row":5,"rows":1,"text":[{"t":"How a contract comes about"}],"size":"small"},
{"id":"g85","type":"words","col":1,"span":8,"row":6,"rows":2,"text":[{"t":"[When an order is binding]"}]},
{"id":"g86","type":"title","col":1,"span":8,"row":8,"rows":1,"text":[{"t":"Prices and payment"}],"size":"small"},
{"id":"g87","type":"words","col":1,"span":8,"row":9,"rows":2,"text":[{"t":"[Which prices hold, and what is in them]\n[Ways to pay, and when]"}]},
{"id":"g88","type":"title","col":1,"span":8,"row":11,"rows":1,"text":[{"t":"Delivery or appointment"}],"size":"small"},
{"id":"g89","type":"words","col":1,"span":8,"row":12,"rows":2,"text":[{"t":"[Where you deliver or work, and how long it takes]"}]},
{"id":"g90","type":"title","col":1,"span":8,"row":14,"rows":1,"text":[{"t":"Changing your mind"}],"size":"small"},
{"id":"g91","type":"words","col":1,"span":8,"row":15,"rows":2,"text":[{"t":"[Whether something can be given back, for how long, and how]"}]},
{"id":"g92","type":"title","col":1,"span":8,"row":17,"rows":1,"text":[{"t":"When something is wrong"}],"size":"small"},
{"id":"g93","type":"words","col":1,"span":8,"row":18,"rows":2,"text":[{"t":"Tell us: "},{"t":"hello@example.com","to":"mailto:hello@example.com"},{"t":"\n[What you do then]"}]},
{"id":"g94","type":"title","col":1,"span":8,"row":20,"rows":1,"text":[{"t":"Which law counts"}],"size":"small"},
{"id":"g95","type":"words","col":1,"span":8,"row":21,"rows":2,"text":[{"t":"[Country]"}]},
{"id":"g96","type":"words","col":1,"span":8,"row":23,"rows":2,"text":[{"t":"Written on [Date]"}]}]}]}])json";
	inline constexpr const char* GuideShared = R"json({"theme":{"look":"harbour","main":"#14507a","second":"#6fb7c9","spark":"#ff9b54","ground":"#f3f8fa","ink":"#10293a","heading":"trebuchet","text":"segoe","corner":22,"room":48},"header":{"arrangement":"side","sticky":true,"name":"Miller","art":"","label":"Come and visit","to":"/site/contact"},"notice":{"title":"","to":""},"menu":[
{"id":"g97","title":"Products","to":"/site/own"},
{"id":"g98","title":"About us","to":"/site/about"},
{"id":"g99","title":"Questions","to":"/site/questions"},
{"id":"g100","title":"Contact","to":"/site/contact"}],"footer":[
{"id":"g101","name":"Footer","background":"dark","items":[
{"id":"g102","type":"words","col":1,"span":4,"row":1,"rows":2,"text":[{"t":"Miller","b":true},{"t":"\nMill Lane 4\n12345 Milltown"}]},
{"id":"g103","type":"words","col":5,"span":4,"row":1,"rows":2,"text":[{"t":"+49 30 1234","to":"tel:+49301234"},{"t":"\n"},{"t":"hello@example.com","to":"mailto:hello@example.com"}]},
{"id":"g104","type":"words","col":9,"span":4,"row":1,"rows":2,"text":[{"t":"Monday to Friday: 9 – 18\nSaturdays by arrangement"}]},
{"id":"g105","type":"words","col":1,"span":12,"row":3,"rows":1,"text":[{"t":"Privacy","to":"/site/privacy"},{"t":" · "},{"t":"Imprint","to":"/site/imprint"},{"t":" · "},{"t":"Terms","to":"/site/terms"}]}],"room":"small"}],"copyright":"© Miller"})json";
} // namespace WebsiteTests
