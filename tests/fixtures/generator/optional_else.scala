import ifj26.*

@main def run(): Unit =
  if true then print("a")
  if false then print("BAD")
  if false then print("BAD") else if true then print("b") else print("BAD")
  print("c")
