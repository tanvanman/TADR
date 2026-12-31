local helper = {}
function helper.report(self)
	print("report", self.id, self.name, self.created, self.shots, self.idles, self.seven, self.cleared,
		self.rocked and math.floor(self.rocked + 0.5), self.hit and math.floor(self.hit + 0.5),
		self.lastHeading, self.lastPitch, self.kept, self.longestReload, self.tilt and math.floor(self.tilt * 10 + 0.5))
end
included = true     -- a global of the file that included this one
return helper
