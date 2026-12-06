local function part(size, pos, color, props)
  local p = Instance.new("Part", workspace)
  p.Size = size; p.Position = pos; p.BrickColor = BrickColor.new(color); p.Anchored = true
  for k, v in pairs(props or {}) do p[k] = v end
  return p
end
part(Vector3.new(4, 20, 4), Vector3.new(-12, 10, -10), "Bright red")
part(Vector3.new(12, 1.2, 8), Vector3.new(10, 4, -14), "Bright blue")
part(Vector3.new(2, 4, 2), Vector3.new(10, 2, -14), "Medium stone grey")
part(Vector3.new(8, 8, 8), Vector3.new(0, 4, -26), "Bright yellow")
part(Vector3.new(4, 4, 4), Vector3.new(-4, 2, -10), "Bright green", {Shape = Enum.PartType.Ball})
local w = Instance.new("WedgePart", workspace); w.Size = Vector3.new(4, 4, 6); w.Position = Vector3.new(6, 2, -4); w.Anchored = true; w.BrickColor = BrickColor.new("Bright orange")
part(Vector3.new(6, 6, 6), Vector3.new(18, 3, -4), "Institutional white", {Transparency = 0.5})
print("demo built")
