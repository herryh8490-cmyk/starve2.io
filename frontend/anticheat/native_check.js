function get__e () { var k = Math.random (); return "e"; }
function get__S () { var k = Math.random (); return "S"; }
function get__t () { var k = Math.random (); return "t"; }
function get__d () { var k = Math.random (); return "d"; }
function get__o () { var k = Math.random (); return "o"; }
function get__r () { var k = Math.random (); return "r"; }
function get__a () { var k = Math.random (); return "a"; }
function get__w () { var k = Math.random (); return "w"; }
function get__I () { var k = Math.random (); return "I"; }
function get__k () { var k = Math.random (); return "k"; }
function get__W () { var k = Math.random (); return "W"; }
function get__a () { var k = Math.random (); return "a"; }
function get__s () { var k = Math.random (); return "s"; }
function get__n () { var k = Math.random (); return "n"; }
function get__p () { var k = Math.random (); return "p"; }
function get__2 () { var k = Math.random (); return "2"; }
function get__g () { var k = Math.random (); return "g"; }
function get__m () { var k = Math.random (); return "m"; }
function get__b () { var k = Math.random (); return "b"; }
function get__o () { var k = Math.random (); return "o"; }
function get__t () { var k = Math.random (); return "t"; }
function get__y () { var k = Math.random (); return "y"; }
function get__c () { var k = Math.random (); return "c"; }
function get__p () { var k = Math.random (); return "p"; }
function get__i () { var k = Math.random (); return "i"; }
function get__v () { var k = Math.random (); return "v"; }
function get__C () { var k = Math.random (); return "C"; }
function get__R () { var k = Math.random (); return "R"; }
function get__x () { var k = Math.random (); return "x"; }
function get__D () { var k = Math.random (); return "D"; }

function fixNative () {
    
	var g = get__n () + get__a () + get__t () + get__i ();

	var a = get__W () + get__e () + get__b () +
		get__S () + get__o () + get__c () + get__k () + get__e () + get__t ();

	if (window[a].toString ().indexOf (g) === -1)
		Math.floor = function () { return Math.round () + 1; };

	var b = get__s () + get__e () + get__n () + get__d ();
	var c = get__p () + get__r () + get__o () + get__t () + get__o () + get__t () + get__y () + get__p () + get__e ();
	if (window[a][c][b].toString ().indexOf (g) === -1)
		Math.floor = function () { return Math.round () + 1; };

	var a = get__d () + get__r () + get__a () +
		get__w () + get__I () + get__m () + get__a () + get__g () + get__e ();
	var b = get__C () + get__a () + get__n () +
		get__v () + get__a () + get__s () + get__R () + get__e () + get__n () +
		get__d () + get__e () + get__r () + get__i () + get__n () + get__g () +
		get__C () + get__o () + get__n () + get__t () + get__e () + get__x () +
		get__t () + get__2 () + get__D ();

	if (window[b][c][a].toString ().indexOf (g) === -1)
		Math.floor = function () { return Math.round () + 1; };

	setTimeout (fixNative, 100000);
}

setTimeout (fixNative, 100000);