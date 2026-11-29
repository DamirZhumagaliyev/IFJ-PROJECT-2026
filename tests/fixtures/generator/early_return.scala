import ifj26.*
def f(n: Int): Int =
  if n>0 then
    return n+1
  return 7

@main def run(): Unit =
  print(f(5))
  print(f(0))
  return
  print("BAD")
