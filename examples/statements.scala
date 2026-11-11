import ifj26.*

@main def start(): Unit =
  val number = 7

  if number < 10 then
    print("small\n")
  else
    print("large\n")

  var i = 0
  while i < 3 do
    print(i)
    print("\n")
    i = i + 1

  i = 1

  while i <= 3 do
    if i == 2 then
      print("two")
    else
      print(i)

    print("\n")
    i = i + 1
    
  i = 0
  while i < 3 do
    val doubled = i * 2
    print(doubled)
    print("\n")
    i = i + 1