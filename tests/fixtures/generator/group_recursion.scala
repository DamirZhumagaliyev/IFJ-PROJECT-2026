import ifj26.*
def sum(n:Int)(acc:Int):Int=
  if n==0 then return acc
  return sum(n-1)(acc+n)

@main def run(): Unit =
  print(sum(4)(0))
