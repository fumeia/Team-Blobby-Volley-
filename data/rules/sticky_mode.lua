__AUTHOR__ = "chameleon"
__TITLE__  = "Crazy Volley - Sticky Mode"
__DESCRIPTION__ = "No jumping during the game."


function HandleInput(player, left, right, up)
	if isgamerunning() then
		return left, right, false
	else
		return left, right, up
	end
end
