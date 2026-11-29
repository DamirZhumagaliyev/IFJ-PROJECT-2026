import ifj26.*

@main def run(): Unit =
  print(false && (1/0>0))
  print(true || (1/0>0))
  print(!false)
